#include <bloomtest/reporter.hpp>

#include <bloomtest/support/text.hpp>

#include <chrono>
#include <cstdio>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace bloom::test {

class JunitReporter : public Reporter {
public:
    explicit JunitReporter(std::ostream& stream) : stream_(stream) {}

    void run_started(const RunStarted& started) override {
        const auto slash = started.executable.find_last_of('/');
        name_ = std::string(slash == std::string_view::npos ? started.executable : started.executable.substr(slash + 1));
    }

    void test_ended(const TestResult& result) override { results_.push_back(result); }

    void run_ended(const RunStarted& started, const Summary& summary,
                   const std::vector<TestResult>& results) override {
        static_cast<void>(started);
        static_cast<void>(results);
        std::string failures;
        std::size_t failed = 0;
        std::size_t errored = 0;
        std::size_t skipped = 0;
        for (const TestResult& result : results_) {
            switch (result.status) {
                case Status::Passed:
                    break;
                case Status::Failed:
                    ++failed;
                    break;
                case Status::Errored:
                    ++errored;
                    break;
                case Status::Skipped:
                    ++skipped;
                    break;
            }
            failures += testcase(result);
        }
        char totals[160];
        std::snprintf(totals, sizeof totals, " tests=\"%zu\" failures=\"%zu\" errors=\"%zu\" skipped=\"%zu\" time=\"%.3f\"",
                      results_.size(), failed, errored, skipped, seconds(summary.duration));
        stream_ << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuites name=" << quoted(name_) << totals << ">\n";
        stream_ << "  <testsuite name=" << quoted(name_) << totals << ">\n" << failures << "  </testsuite>\n</testsuites>\n";
        stream_.flush();
    }

private:
    static double seconds(Duration duration) {
        return static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count()) / 1e6;
    }

    static std::string escaped(std::string_view text) {
        std::string out;
        for (const char raw : text) {
            const auto c = static_cast<unsigned char>(raw);
            switch (c) {
                case '&':
                    out += "&amp;";
                    break;
                case '<':
                    out += "&lt;";
                    break;
                case '>':
                    out += "&gt;";
                    break;
                case '"':
                    out += "&quot;";
                    break;
                case '\'':
                    out += "&apos;";
                    break;
                default:

                    if (c >= 0x20 && c != 0x7F) {
                        out.push_back(static_cast<char>(c));
                    } else {
                        out += "\xEF\xBF\xBD";
                    }
                    break;
            }
        }
        return out;
    }

    static std::string quoted(std::string_view text) { return "\"" + escaped(text) + "\""; }

    static std::string details(const TestResult& result) {
        std::string text;
        for (const Assertion& record : result.records) {
            if (record.outcome == Outcome::Passed || record.outcome == Outcome::Warning) {
                continue;
            }
            text += std::string(record.where.file) + ":" + std::to_string(record.where.line) + ": " +
                    record.macro_name;
            if (record.expression[0] != '\0') {
                text += "(";
                text += record.expression;
                text += ")";
            }
            text += '\n';
            if (!record.expansion.empty()) {
                text += record.expansion;
                text += '\n';
            }
            if (!record.message.empty()) {
                text += record.message;
                text += '\n';
            }
            if (!record.context.empty()) {
                text += record.context;
                text += '\n';
            }
        }
        if (!result.problem.empty()) {
            text += result.problem;
            text += '\n';
        }
        return text;
    }

    static std::string first_line(const std::string& text) {
        const std::vector<std::string> all = text::lines(text);
        return all.empty() ? std::string() : all.front();
    }

    std::string testcase(const TestResult& result) const {
        char timing[48];
        std::snprintf(timing, sizeof timing, " time=\"%.6f\"", seconds(result.duration));
        std::string tag = "    <testcase classname=" + quoted(result.info->suite) + " name=" + quoted(result.info->name);
        if (result.info->where.valid()) {
            tag += " file=" + quoted(result.info->where.file) + " line=\"" + std::to_string(result.info->where.line) + "\"";
        }
        tag += timing;
        if (result.status == Status::Passed) {
            return tag + "/>\n";
        }
        const std::string body = details(result);
        switch (result.status) {
            case Status::Failed:
                return tag + "><failure message=" + quoted(first_line(body)) + ">" + escaped(body) +
                       "</failure></testcase>\n";
            case Status::Errored:
                return tag + "><error message=" + quoted(first_line(body)) + ">" + escaped(body) +
                       "</error></testcase>\n";
            case Status::Skipped:
                return tag + "><skipped message=" + quoted(first_line(result.problem)) + "/></testcase>\n";
            case Status::Passed:
                break;
        }
        return tag + "/>\n";
    }

    std::ostream& stream_;
    std::string name_ = "tests";
    std::vector<TestResult> results_;
};

std::unique_ptr<Reporter> make_junit_reporter(std::ostream& stream) {
    return std::make_unique<JunitReporter>(stream);
}

}
