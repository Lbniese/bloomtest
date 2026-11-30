#include <bloomtest/reporter.hpp>

#include <bloomtest/support/text.hpp>
#include <bloomtest/version.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iomanip>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace bloom::test {

std::unique_ptr<Reporter> make_json_reporter(std::ostream& stream);
std::unique_ptr<Reporter> make_junit_reporter(std::ostream& stream);

std::optional<Format> parse_format(std::string_view name) {
    if (name == "console") {
        return Format::Console;
    }
    if (name == "json") {
        return Format::Json;
    }
    if (name == "junit") {
        return Format::Junit;
    }
    return std::nullopt;
}

namespace {

constexpr const char* kReset = "\033[0m";
constexpr const char* kRed = "\033[31m";
constexpr const char* kGreen = "\033[32m";
constexpr const char* kYellow = "\033[33m";
constexpr const char* kMagenta = "\033[35m";
constexpr const char* kBold = "\033[1m";

std::string duration_text(Duration duration) {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    char buffer[48];
    if (ms < 1000) {
        std::snprintf(buffer, sizeof buffer, "%lld ms", static_cast<long long>(ms));
    } else {
        std::snprintf(buffer, sizeof buffer, "%.3f s", static_cast<double>(ms) / 1000.0);
    }
    return buffer;
}

std::string executable_name(std::string_view path) {
    const auto slash = path.find_last_of('/');
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string first_line(const std::string& text) {
    const auto newline = text.find('\n');
    return newline == std::string::npos ? text : text.substr(0, newline);
}

std::string location(const SourceLocation& where) {
    return where.valid() ? std::string(where.file) + ":" + std::to_string(where.line) : std::string();
}

const Assertion* explanation(const TestResult& result) noexcept {
    for (const Assertion& record : result.records) {
        if (record.outcome == Outcome::Failed || record.outcome == Outcome::Unmet ||
            record.outcome == Outcome::Skipped) {
            return &record;
        }
    }
    return nullptr;
}

std::string reason_of(const TestResult& result) {
    if (const Assertion* record = explanation(result)) {
        if (!record->message.empty()) {
            return record->message;
        }
        return record->context.empty() ? record->expansion : record->context;
    }
    return result.problem;
}

std::vector<const TestResult*> with_status(const std::vector<TestResult>& results, Status status) {
    std::vector<const TestResult*> found;
    for (const TestResult& result : results) {
        if (result.status == status) {
            found.push_back(&result);
        }
    }
    return found;
}

class ConsoleReporter : public Reporter {
public:
    ConsoleReporter(std::ostream& stream, const ReporterOptions& options)
        : stream_(stream), options_(options), color_(options.color) {}

    void run_started(const RunStarted& started) override {
        stream_ << "BloomTest " << BLOOMTEST_VERSION_STRING << "  " << executable_name(started.executable)
                << ": " << started.selected << (started.selected == 1 ? " test" : " tests");
        if (started.seed != 0) {
            stream_ << "  (random order, seed " << started.seed << ")";
        }
        stream_ << "\n\n";
        stream_.flush();
    }

    void message(const Message& message) override {
        if (message.test == nullptr) {
            print_message(message);
            stream_.flush();
            return;
        }

        pending_.push_back(message);
    }

    void test_ended(const TestResult& result) override {
        const bool passed = result.status == Status::Passed;
        bool printed = false;
        if (!passed || options_.list_success) {
            print_header(result);
            if (!passed) {
                print_records(result);
            }
            printed = true;
        }
        for (const Message& message : pending_) {
            if (!passed || options_.show_output || message.severity == Severity::Warning) {
                print_message(message);
                printed = true;
            }
        }
        pending_.clear();
        if (printed) {
            stream_ << '\n';
        }
        stream_.flush();
    }

    void run_ended(const RunStarted&, const Summary& summary,
                   const std::vector<TestResult>& results) override {
        const std::vector<const TestResult*> failed = with_status(results, Status::Failed);
        const std::vector<const TestResult*> errored = with_status(results, Status::Errored);
        const std::vector<const TestResult*> skipped = with_status(results, Status::Skipped);
        if (!failed.empty() || !errored.empty() || !skipped.empty() || summary.stopped_early) {
            stream_ << std::string(78, '=') << '\n';
        }
        if (!failed.empty()) {
            stream_ << paint("Failed tests:", kRed) << '\n';
            for (const TestResult* result : failed) {
                stream_ << "  " << result->info->id << suffix(*result) << '\n';
            }
            stream_ << '\n';
        }
        if (!errored.empty()) {
            stream_ << paint("Errored (a required prerequisite was not met):", kMagenta) << '\n';
            for (const TestResult* result : errored) {
                stream_ << "  " << result->info->id << " — " << first_line(reason_of(*result)) << '\n';
            }
            stream_ << '\n';
        }
        if (!skipped.empty()) {
            stream_ << paint("Skipped (optional prerequisites absent):", kYellow) << '\n';
            for (const TestResult* result : skipped) {
                stream_ << "  " << result->info->id << " — " << first_line(reason_of(*result)) << '\n';
            }
            stream_ << '\n';
        }
        if (summary.stopped_early) {
            stream_ << "Stopped early: " << summary.stop_reason << " (--stop-on-failure).\n\n";
        }
        if (options_.durations > 0 && results.size() > 1) {
            print_durations(results);
        }
        if (summary.selected == 0) {
            stream_ << "No tests matched.\n\n";
        }
        stream_ << summary_line(summary) << '\n';
        stream_.flush();
    }

private:
    std::string paint(std::string_view text, std::string_view begin) const {
        return color_ ? std::string(begin) + std::string(text) + kReset : std::string(text);
    }

    static std::string suffix(const TestResult& result) {
        const std::string where = location(result.info->where);
        return where.empty() ? std::string() : "  (" + where + ")";
    }

    void lines(const std::string& text, std::string_view indent) {
        for (const std::string& line : text::lines(text)) {
            stream_ << indent << line << '\n';
        }
    }

    void print_header(const TestResult& result) {
        std::string_view label = "PASS";
        std::string_view color = kGreen;
        switch (result.status) {
            case Status::Passed:
                break;
            case Status::Failed:
                label = "FAIL";
                color = kRed;
                break;
            case Status::Skipped:
                label = "SKIP";
                color = kYellow;
                break;
            case Status::Errored:
                label = "ERROR";
                color = kMagenta;
                break;
        }
        std::string title(label);
        title.append(6 - label.size(), ' ');
        stream_ << paint(title, std::string(kBold) + std::string(color)) << ' ' << result.info->id
                << suffix(result) << '\n';
    }

    void print_message(const Message& message) {
        const std::string where = location(message.where);
        stream_ << "      " << (where.empty() ? std::string() : where + ": ")
                << (message.severity == Severity::Warning ? "warning: " : "message: ")
                << first_line(message.text) << '\n';
        const auto newline = message.text.find('\n');
        if (newline != std::string::npos) {
            lines(message.text.substr(newline + 1), "        ");
        }
    }

    void print_records(const TestResult& result) {
        for (const Assertion& record : result.records) {
            if (record.outcome == Outcome::Passed) {
                continue;
            }
            const std::string where = location(record.where);
            const std::string at = where.empty() ? std::string("      ") : "      " + where + ": ";
            const std::string_view macro_name = record.macro_name;
            if (record.outcome == Outcome::Failed && macro_name == "exception") {
                stream_ << at << "uncaught exception " << record.expansion << '\n';
            } else if (record.outcome == Outcome::Failed) {
                stream_ << at << macro_name;
                if (record.expression[0] != '\0') {
                    stream_ << '(' << record.expression << ')';
                }
                stream_ << '\n';
                if (!record.expansion.empty()) {
                    lines(record.expansion, "        ");
                }
            } else if (record.outcome == Outcome::Unmet) {
                stream_ << at << "prerequisite unmet: " << record.message << '\n';
            } else if (record.outcome == Outcome::Skipped) {
                stream_ << at << record.message << '\n';
            } else if (record.outcome == Outcome::Warning) {
                stream_ << at << "warning: " << record.message << '\n';
            }
            if (record.outcome == Outcome::Failed && macro_name != "exception" && !record.message.empty()) {
                lines(record.message, "        ");
            }
            if (!record.context.empty()) {
                lines(record.context, "        | ");
            }
        }
        if (explanation(result) == nullptr && !result.problem.empty()) {
            lines(result.problem, "      ");
        }
    }

    void print_durations(const std::vector<TestResult>& results) {
        std::vector<const TestResult*> ranked;
        for (const TestResult& result : results) {
            ranked.push_back(&result);
        }
        const std::size_t shown = std::min(options_.durations, ranked.size());
        const auto cut = ranked.begin() + static_cast<std::ptrdiff_t>(shown);
        std::partial_sort(ranked.begin(), cut, ranked.end(),
                          [](const TestResult* a, const TestResult* b) { return a->duration > b->duration; });
        stream_ << "Slowest tests:\n";
        for (std::size_t index = 0; index < shown; ++index) {
            stream_ << "  " << std::setw(10) << duration_text(ranked[index]->duration) << "  "
                    << ranked[index]->info->id << '\n';
        }
        stream_ << '\n';
    }

    std::string summary_line(const Summary& summary) {
        std::string parts = std::to_string(summary.passed) + " passed";
        if (summary.failed != 0) {
            parts += ", " + std::to_string(summary.failed) + " failed";
        }
        if (summary.errored != 0) {
            parts += ", " + std::to_string(summary.errored) + " errored";
        }
        if (summary.skipped != 0) {
            parts += ", " + std::to_string(summary.skipped) + " skipped";
        }
        const std::size_t ran = summary.passed + summary.failed + summary.errored + summary.skipped;
        std::string text;
        if (summary.stopped_early) {
            text = std::to_string(ran) + " of " + std::to_string(summary.selected) + " tests: " + parts;
        } else {
            text = std::to_string(summary.selected) + (summary.selected == 1 ? " test: " : " tests: ") + parts;
        }
        text += " in " + duration_text(summary.duration);
        return paint(text, summary.not_passed() == 0 ? std::string(kGreen) : std::string(kBold) + kRed);
    }

    std::ostream& stream_;
    const ReporterOptions options_;
    bool color_;
    std::vector<Message> pending_;
};

}

std::unique_ptr<Reporter> make_reporter(Format format, std::ostream& stream,
                                        const ReporterOptions& options) {
    switch (format) {
        case Format::Console:
            return std::make_unique<ConsoleReporter>(stream, options);
        case Format::Json:
            return make_json_reporter(stream);
        case Format::Junit:
            return make_junit_reporter(stream);
    }
    return std::make_unique<ConsoleReporter>(stream, options);
}

}
