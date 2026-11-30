#include "selftest.hpp"
#include <thread>
#include <csignal>

using namespace bloom::test;

BLOOMTEST("audit", "returned results retain identities after registry destruction and copying") {
    const auto produce = [] {
        Registry registry;
        registry.add(detail::make_info("lifetime", std::string(256, 'x'), SourceLocation::current()), [] {});
        RunOptions options;
        options.handle_signals = false;
        options.reporters.clear();
        return run(options, registry).results.front();
    };
    const TestResult first = produce();
    const TestResult copied = first;
    BLOOMTEST_CHECK(copied.info->suite == "lifetime");
    BLOOMTEST_CHECK(copied.info->name == std::string(256, 'x'));
}

BLOOMTEST("audit", "child wait returns the final drained output") {
    for (int attempt = 0; attempt != 50; ++attempt) {
        proc::Child child = proc::Child::spawn({"/bin/sh", "-c", "head -c 65536 /dev/zero"}, {});
        const proc::Result result = child.wait(std::chrono::seconds(5));
        BLOOMTEST_REQUIRE_SUCCEEDED(result);
        BLOOMTEST_REQUIRE(result.out.size() == 65536);
        BLOOMTEST_REQUIRE(result.out == child.stdout_text());
    }
}

BLOOMTEST("audit", "watchdog gives each consecutive test its own deadline") {
    selftest::Scratch scratch;
    for (int index = 0; index != 30; ++index) {
        scratch.add("deadline", std::to_string(index), [] {
            sleep_for(std::chrono::milliseconds(10));
        });
    }
    const auto ran = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.timeout = std::chrono::milliseconds(100);
    });
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::success);
    BLOOMTEST_CHECK(ran.run.summary.passed == 30);
}

BLOOMTEST("audit", "a failed reporter stream fails the run explicitly") {
    Registry registry;
    registry.add(detail::make_info("output", "case", SourceLocation::current()), [] {});
    std::ostringstream broken;
    broken.setstate(std::ios::badbit);
    RunOptions options;
    options.handle_signals = false;
    options.sink = &broken;
    BLOOMTEST_CHECK(run(options, registry).exit_code == exit_code::internal);
    options.list = true;
    BLOOMTEST_CHECK(run(options, registry).exit_code == exit_code::internal);
}

BLOOMTEST("audit", "skipping after a failed assertion cannot pass the run") {
    selftest::Scratch scratch;
    scratch.add("status", "failure then skip", [] {
        BLOOMTEST_CHECK(false);
        skip("optional prerequisite");
    });
    const auto ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(ran.run.summary.failed == 1);
    BLOOMTEST_CHECK(ran.run.summary.skipped == 0);
}

BLOOMTEST("audit", "stop on failure honors a failing teardown") {
    selftest::Scratch scratch;
    scratch.add("a", "first", [] {});
    scratch.add("b", "second", [] { BLOOMTEST_FAIL("must not execute"); });
    scratch.registry.add_after_suite("a", [] { BLOOMTEST_FAIL("teardown failed"); });
    const auto ran = selftest::run_scratch(scratch, [](RunOptions& options) { options.stop_on_failure = true; });
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(ran.run.summary.stopped_early);
    BLOOMTEST_CHECK(ran.run.summary.passed == 1);
    BLOOMTEST_CHECK(ran.run.summary.failed == 1);
}

BLOOMTEST("audit", "reporter message callbacks may query the current test") {
    struct QueryReporter : Reporter {
        bool observed = false;
        void message(const Message& message) override { observed = current_test() == message.test; }
    };
    Registry registry;
    registry.add(detail::make_info("callback", "query", SourceLocation::current()), [] { BLOOMTEST_MESSAGE("hello"); });
    std::vector<std::unique_ptr<Reporter>> reporters;
    auto query = std::make_unique<QueryReporter>();
    auto* observer = query.get();
    reporters.push_back(std::move(query));
    RunOptions options;
    options.handle_signals = false;
    options.timeout = std::chrono::milliseconds(500);
    const auto ran = run(options, registry, reporters);
    BLOOMTEST_CHECK(ran.exit_code == exit_code::success);
    BLOOMTEST_CHECK(observer->observed);
}

BLOOMTEST("audit", "reporter exceptions fail explicitly and leave the session usable") {
    struct ThrowReporter : Reporter {
        void message(const Message&) override { throw std::runtime_error("reporter failed"); }
    };
    selftest::Scratch scratch;
    scratch.add("callback", "throw", [] { BLOOMTEST_MESSAGE("hello"); });
    std::vector<std::unique_ptr<Reporter>> reporters;
    reporters.push_back(std::make_unique<ThrowReporter>());
    RunOptions options;
    options.handle_signals = false;
    const TestInfo* outer = current_test();
    BLOOMTEST_CHECK(run(options, scratch.registry, reporters).exit_code == exit_code::internal);
    BLOOMTEST_CHECK(current_test() == outer);
    BLOOMTEST_CHECK(selftest::run_scratch(scratch, [](RunOptions&) {}).run.exit_code == exit_code::success);
}

BLOOMTEST("audit", "a nested run preserves references to the outer temporary directory") {
    const auto& directory = tmp_dir();
    const auto* address = &directory;
    const auto path = directory;
    selftest::Scratch scratch;
    scratch.add("nested", "temporary", [] { static_cast<void>(tmp_dir()); });
    const auto ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::success);
    BLOOMTEST_CHECK(&tmp_dir() == address);
    BLOOMTEST_CHECK(directory == path);
}

BLOOMTEST("audit", "overlapping runs are rejected without invoking their tests") {
    Registry registry;
    bool invoked = false;
    registry.add(detail::make_info("overlap", "blocked", SourceLocation::current()), [&] { invoked = true; });
    int status = 0;
    std::thread other([&] {
        RunOptions options;
        options.handle_signals = false;
        options.reporters.clear();
        status = run(options, registry).exit_code;
    });
    other.join();
    BLOOMTEST_CHECK(status == exit_code::internal);
    BLOOMTEST_CHECK_FALSE(invoked);
}

BLOOMTEST("audit", "CLI reports a truncated output file as an internal error") {
    const auto destination = tmp_dir() / "report.json";
    proc::Options options;
    options.set_env("BLOOMTEST_FIXTURE_FILE_LIMIT", "1");
    const auto result = proc::run({BLOOMTEST_FIXTURE_EXECUTABLE, "pass", "-r", "json", "-o", destination.string()}, options);
    BLOOMTEST_CHECK(result.exit_code == exit_code::internal);
    BLOOMTEST_CHECK_CONTAINS(result.err, "cannot write reporter output");
    BLOOMTEST_CHECK(fs::size(destination) == 0);
}

BLOOMTEST("audit", "a crash after a nested run identifies the enclosing test") {
    const auto result = proc::run({BLOOMTEST_FIXTURE_EXECUTABLE, "audit-crash/nested"});
    BLOOMTEST_CHECK(result.signal == SIGABRT);
    BLOOMTEST_CHECK_CONTAINS(result.err, "while running test 'audit-crash/nested'");
}
