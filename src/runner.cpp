#include "recorder.hpp"
#include "signals.hpp"
#include "temp.hpp"

#include <bloomtest/runner.hpp>
#include <bloomtest/support/text.hpp>
#include <bloomtest/support/time.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <utility>
#include <vector>

#include <dlfcn.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace bloom::test {

namespace {

std::filesystem::path locate_executable() {
    std::error_code code;
#if defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        throw std::runtime_error("bloomtest: cannot locate the running program");
    }
    const std::filesystem::path resolved = std::filesystem::canonical(buffer.c_str(), code);
    return code ? std::filesystem::path(buffer.c_str()) : resolved;
#elif defined(__linux__)
    return std::filesystem::read_symlink("/proc/self/exe");
#else
    Dl_info info {};
    if (dladdr(reinterpret_cast<const void*>(&locate_executable), &info) == 0 || info.dli_fname == nullptr) {
        throw std::runtime_error("bloomtest: cannot locate the running program");
    }
    return std::filesystem::absolute(info.dli_fname, code);
#endif
}

void record_unexpected(const SourceLocation& where, std::string expansion) {
    Assertion record;
    record.outcome = Outcome::Failed;
    record.macro_name = "exception";
    record.where = where;
    record.message = "the test raised " + expansion;
    record.expansion = std::move(expansion);
    detail::recorder().record(std::move(record), detail::Fatality::Continue);
}

TestResult execute(detail::Hub& hub, const TestInfo& info, const std::function<void()>& body, bool keep_temp) {
    TestResult result;
    result.retain_info(info);
    hub.test_started(*result.info);
    detail::set_crash_context(result.info);
    const Clock::time_point start = Clock::now();
    detail::recorder().begin(result, hub, keep_temp);
    bool status_set = false;
    try {
        body();
    } catch (const TestAborted&) {

    } catch (const TestSkipped& signal) {
        result.status = Status::Skipped;
        result.problem = signal.reason;
        status_set = true;
    } catch (const TestUnmet& signal) {
        result.status = Status::Errored;
        result.problem = signal.reason;
        status_set = true;
    } catch (const std::exception& error) {
        record_unexpected(info.where, detail::type_name(typeid(error)) + ": " + error.what());
    } catch (...) {
        record_unexpected(info.where, "an object that is not a std::exception");
    }
    result.duration = Clock::now() - start;
    detail::recorder().end();
    detail::set_crash_context(current_test());
    if (!status_set || result.status == Status::Skipped) {
        if (result.count(Outcome::Failed) != 0) {
            result.status = Status::Failed;
        } else if (result.count(Outcome::Unmet) != 0) {
            result.status = Status::Errored;
        } else if (result.count(Outcome::Skipped) != 0) {
            result.status = Status::Skipped;
        }
    }
    hub.test_ended(result);
    return result;
}

bool has_wildcard(std::string_view spec) noexcept {
    return spec.find_first_of("*?[") != std::string_view::npos;
}

bool matches(std::string_view spec, std::string_view id) noexcept {
    if (spec == id) {
        return true;
    }
    if (has_wildcard(spec)) {
        return text::glob(spec, id);
    }
    return id.find(spec) != std::string_view::npos;
}

std::vector<const TestCase*> select(const Registry& registry, const std::vector<std::string>& filters,
                                    std::set<std::string>& duplicates) {
    std::map<std::string, std::size_t> seen;
    std::vector<const TestCase*> selected;
    for (const TestCase& test : registry.cases()) {
        ++seen[test.info.id];
        if (filters.empty() || std::any_of(filters.begin(), filters.end(), [&](const std::string& spec) {
                return matches(spec, test.info.id);
            })) {
            selected.push_back(&test);
        }
    }
    for (const auto& [id, times] : seen) {
        if (times > 1) {
            duplicates.insert(id);
        }
    }
    return selected;
}

class Watchdog {
public:
    explicit Watchdog(std::chrono::milliseconds limit) : limit_(limit), thread_([this] { loop(); }) {}

    ~Watchdog() {
        {
            const std::scoped_lock lock(mutex_);
            stopped_ = true;
        }
        changed_.notify_all();
        thread_.join();
    }

    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;

    void arm(const TestInfo& info) {
        {
            const std::scoped_lock lock(mutex_);
            info_ = &info;
            armed_ = true;
            ++generation_;
        }
        changed_.notify_all();
    }

    void disarm() {
        {
            const std::scoped_lock lock(mutex_);
            armed_ = false;
        }
        changed_.notify_all();
    }

private:
    void loop() {
        std::unique_lock lock(mutex_);
        while (!stopped_) {
            if (!armed_) {
                changed_.wait(lock, [&] { return armed_ || stopped_; });
                continue;
            }
            const std::uint64_t generation = generation_;
            const bool disarmed = changed_.wait_for(lock, limit_, [&] {
                return !armed_ || stopped_ || generation_ != generation;
            });
            if (disarmed) {
                continue;
            }
            const TestInfo* info = info_;
            lock.unlock();
            std::fprintf(stderr,
                         "\nbloomtest: test '%s' (%.*s:%u) ran past --timeout %lld ms; the process is stopped.\n",
                         info->id.c_str(), static_cast<int>(info->where.file.size()), info->where.file.data(),
                         info->where.line, static_cast<long long>(limit_.count()));
            std::fflush(nullptr);
            std::_Exit(exit_code::internal);
        }
    }

    std::chrono::milliseconds limit_;
    std::mutex mutex_;
    std::condition_variable changed_;
    const TestInfo* info_ = nullptr;
    bool armed_ = false;
    bool stopped_ = false;
    std::uint64_t generation_ = 0;
    std::thread thread_;
};

struct SuiteRun {
    std::size_t remaining = 0;
    bool before_done = false;
    Status setup = Status::Passed;
    std::string setup_problem;
};

Status worse(Status a, Status b) noexcept {
    const auto rank = [](Status status) {
        switch (status) {
            case Status::Errored:
                return 3;
            case Status::Failed:
                return 2;
            case Status::Skipped:
                return 1;
            case Status::Passed:
                return 0;
        }
        return 0;
    };
    return rank(a) >= rank(b) ? a : b;
}

void count(Summary& summary, Status status) {
    switch (status) {
        case Status::Passed:
            ++summary.passed;
            break;
        case Status::Failed:
            ++summary.failed;
            break;
        case Status::Errored:
            ++summary.errored;
            break;
        case Status::Skipped:
            ++summary.skipped;
            break;
    }
}

std::string describe(const TestResult& result) {
    for (const Assertion& record : result.records) {
        if (record.outcome == Outcome::Failed || record.outcome == Outcome::Unmet ||
            record.outcome == Outcome::Skipped) {
            if (!record.message.empty()) {
                return record.message;
            }
            return record.context.empty() ? record.expansion : record.context;
        }
    }
    return result.problem;
}

struct HookOutcome {
    Status status = Status::Passed;
    std::string problem;
};

RunResult run_all(const RunOptions& options, Registry& registry,
                  const std::vector<std::unique_ptr<Reporter>>& given) {
    RunResult outcome;
    Summary& summary = outcome.summary;
    std::ostream& sink = *(options.sink != nullptr ? options.sink : &std::cout);

    detail::Hub hub;
    std::vector<std::unique_ptr<Reporter>> owned;
    std::vector<std::unique_ptr<std::ostream>> streams;
    for (const auto& reporter : given) {
        hub.add(reporter.get());
    }
    if (given.empty()) {
        for (const ReporterSpec& spec : options.reporters) {
            std::ostream* stream = &sink;
            if (!spec.path.empty()) {
                auto file = std::make_unique<std::ofstream>(spec.path, std::ios::out | std::ios::trunc);
                if (!*file) {
                    throw UsageError("cannot write " + spec.path);
                }
                stream = file.get();
                streams.push_back(std::move(file));
            }
            owned.push_back(make_reporter(spec.format, *stream, options.reporter));
            hub.add(owned.back().get());
        }
    }

    try {
        registry.run_init_hooks_once();
        registry.close_registration();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "bloomtest: a BLOOMTEST_INIT hook raised %s: %s\n",
                     detail::type_name(typeid(error)).c_str(), error.what());
        return outcome;
    } catch (...) {
        std::fprintf(stderr, "bloomtest: a BLOOMTEST_INIT hook raised an unknown exception\n");
        return outcome;
    }

    std::set<std::string> duplicates;
    std::vector<const TestCase*> selected = select(registry, options.filters, duplicates);
    if (!duplicates.empty()) {
        std::fprintf(stderr, "bloomtest: test ids must be unique; registered twice:\n");
        for (const std::string& id : duplicates) {
            std::fprintf(stderr, "  %s\n", id.c_str());
        }
        return outcome;
    }
    summary.selected = selected.size();

    std::uint64_t seed = 0;
    if (options.order == RunOptions::Order::Random) {
        using engine_t = std::mt19937_64;
        seed = options.seed != 0 ? options.seed : static_cast<std::uint64_t>(std::random_device{}());
        engine_t engine{seed};
        std::shuffle(selected.begin(), selected.end(), engine);
    } else {
        std::stable_sort(selected.begin(), selected.end(),
                         [](const TestCase* a, const TestCase* b) { return a->info.id < b->info.id; });
    }

    if (options.list || options.list_suites) {
        if (options.list) {
            for (const TestCase* test : selected) {
                sink << test->info.id << '\n';
            }
        }
        if (options.list_suites) {
            std::map<std::string, std::size_t, std::less<>> counts;
            for (const TestCase* test : selected) {
                ++counts[test->info.suite];
            }
            for (const auto& [suite, tests] : counts) {
                sink << suite << "  " << tests << '\n';
            }
        }
        sink.flush();
        if (!sink) {
            throw std::runtime_error("cannot write test discovery output");
        }
        outcome.exit_code =
            selected.empty() && !options.allow_empty ? exit_code::no_tests : exit_code::success;
        return outcome;
    }

    if (options.handle_signals) {
        if (!detail::install_crash_handlers()) {
            throw std::runtime_error("cannot install crash handlers");
        }
    }
    const std::string program = executable_path().string();
    const RunStarted started{program, selected.size(), seed};
    const Clock::time_point began = Clock::now();
    hub.run_started(started);

    std::map<std::string, SuiteRun, std::less<>> suites;
    for (const TestCase* test : selected) {
        if (!registry.before_suite(test->info.suite).empty() ||
            !registry.after_suite(test->info.suite).empty()) {
            ++suites[test->info.suite].remaining;
        }
    }

    std::unique_ptr<Watchdog> watchdog;
    if (options.timeout.has_value()) {
        watchdog = std::make_unique<Watchdog>(*options.timeout);
    }

    const auto run_hooks = [&](std::string_view suite, const char* label,
                               const std::vector<Registry::Hook>& hooks) {
        HookOutcome outcome_of_hooks;
        const TestInfo& info = registry.hook_info(suite, label);
        for (const auto& hook : hooks) {
            outcome.results.push_back(execute(hub, info, hook, options.keep_temp));
            const TestResult& result = outcome.results.back();
            if (result.status != Status::Passed) {
                outcome_of_hooks.status = worse(outcome_of_hooks.status, result.status);
                outcome_of_hooks.problem = describe(result);
                count(summary, result.status);
            }
        }
        return outcome_of_hooks;
    };

    for (const TestCase* test : selected) {
        const auto suite = suites.find(test->info.suite);
        if (suite != suites.end() && !suite->second.before_done) {
            suite->second.before_done = true;
            const HookOutcome setup = run_hooks(test->info.suite, "<before-suite>",
                                                registry.before_suite(test->info.suite));
            suite->second.setup = setup.status;
            suite->second.setup_problem = setup.problem;
        }

        TestResult result;
        if (suite != suites.end() && suite->second.setup != Status::Passed) {

            result.retain_info(test->info);
            const bool skipped = suite->second.setup == Status::Skipped;
            result.status = skipped ? Status::Skipped : Status::Errored;
            result.problem = skipped ? "suite setup skipped: " + suite->second.setup_problem
                                     : "suite setup failed: " + suite->second.setup_problem;
            hub.test_started(*result.info);
            hub.test_ended(result);
        } else {
            if (watchdog) {
                watchdog->arm(test->info);
            }
            result = execute(hub, test->info, test->invoke, options.keep_temp);
            if (watchdog) {
                watchdog->disarm();
            }
        }
        count(summary, result.status);
        bool did_not_pass = result.status == Status::Failed || result.status == Status::Errored;
        outcome.results.push_back(std::move(result));

        if (suite != suites.end() && --suite->second.remaining == 0) {
            const HookOutcome teardown =
                run_hooks(test->info.suite, "<after-suite>", registry.after_suite(test->info.suite));
            did_not_pass = did_not_pass || teardown.status == Status::Failed || teardown.status == Status::Errored;
        }
        if (options.stop_on_failure && did_not_pass) {
            summary.stopped_early = true;
            summary.stop_reason = outcome.results.back().info->id + " did not pass";
            break;
        }
    }

    for (auto& [suite, run] : suites) {
        if (run.remaining > 0 && run.before_done) {
            static_cast<void>(run_hooks(suite, "<after-suite>", registry.after_suite(suite)));
        }
    }

    summary.duration = Clock::now() - began;
    hub.run_ended(started, summary, outcome.results);
    hub.rethrow_failure();
    for (const auto& stream : streams) {
        stream->flush();
        if (!*stream) {
            throw std::runtime_error("cannot write reporter output");
        }
    }
    sink.flush();
    if (!sink) {
        throw std::runtime_error("cannot write reporter output");
    }
    outcome.exit_code = summary.not_passed() > 0         ? exit_code::failures
                        : selected.empty() && !options.allow_empty ? exit_code::no_tests
                                                                   : exit_code::success;
    return outcome;
}

}

const std::filesystem::path& executable_path() {
    static const std::filesystem::path path = locate_executable();
    return path;
}

const TestInfo* current_test() {
    return detail::recorder().test();
}

RunResult run(const RunOptions& options, Registry& registry,
              const std::vector<std::unique_ptr<Reporter>>& reporters) {

    static std::recursive_mutex session_mutex;
    const std::unique_lock session_lock(session_mutex, std::try_to_lock);
    if (!session_lock.owns_lock()) {
        std::fprintf(stderr, "bloomtest: overlapping runs are not supported\n");
        return RunResult{};
    }
    try {
        return run_all(options, registry, reporters);
    } catch (const UsageError& error) {
        std::fprintf(stderr, "bloomtest: %s\n", error.what());
        RunResult outcome;
        outcome.exit_code = exit_code::usage;
        return outcome;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "bloomtest: internal error: %s\n", error.what());
        return RunResult{};
    } catch (...) {
        std::fprintf(stderr, "bloomtest: internal error: an unknown exception escaped the runner\n");
        return RunResult{};
    }
}

}
