#include <bloomtest/reporter.hpp>
#include <bloomtest/support/json.hpp>
#include <bloomtest/version.hpp>

#include <chrono>
#include <cstdint>
#include <ctime>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace bloom::test {

class JsonReporter : public Reporter {
public:
    explicit JsonReporter(std::ostream& stream) : stream_(stream), started_at_(std::time(nullptr)) {}

    void test_started(const TestInfo& info) override { current_ = &info; }

    void message(const Message& message) override {
        messages_.emplace_back(current_, message);
    }

    void test_ended(const TestResult& result) override {
        results_.push_back(result);
    }

    void run_ended(const RunStarted& started, const Summary& summary,
                   const std::vector<TestResult>& results) override {
        json::Value document = json::Value::object();
        json::Value framework = json::Value::object();
        framework["name"] = "BloomTest";
        framework["version"] = BLOOMTEST_VERSION_STRING;
        document["framework"] = std::move(framework);
        document["executable"] = std::string(started.executable);
        document["started"] = timestamp();
        document["seed"] = static_cast<std::int64_t>(started.seed);

        json::Value totals = json::Value::object();
        totals["selected"] = static_cast<std::int64_t>(summary.selected);
        totals["passed"] = static_cast<std::int64_t>(summary.passed);
        totals["failed"] = static_cast<std::int64_t>(summary.failed);
        totals["errored"] = static_cast<std::int64_t>(summary.errored);
        totals["skipped"] = static_cast<std::int64_t>(summary.skipped);
        totals["duration_ms"] = milliseconds(summary.duration);
        totals["stopped_early"] = summary.stopped_early;
        totals["stop_reason"] = summary.stop_reason;
        document["summary"] = std::move(totals);

        json::Value tests = json::Value::array();
        for (const TestResult& result : results) {
            tests.push_back(describe(result));
        }
        document["tests"] = std::move(tests);
        stream_ << document.dump(2) << '\n';
        stream_.flush();
    }

private:
    static double milliseconds(Duration duration) {
        return static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count()) /
               1000.0;
    }

    std::string timestamp() const {
        std::tm utc {};
        gmtime_r(&started_at_, &utc);
        char text[32];
        std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &utc);
        return text;
    }

    static json::Value source(const SourceLocation& where) {
        json::Value where_object = json::Value::object();
        where_object["file"] = std::string(where.file);
        where_object["line"] = static_cast<std::int64_t>(where.line);
        where_object["function"] = std::string(where.function);
        return where_object;
    }

    json::Value describe(const TestResult& result) const {
        json::Value test = json::Value::object();
        test["id"] = result.info->id;
        test["suite"] = result.info->suite;
        test["name"] = result.info->name;
        test["file"] = std::string(result.info->where.file);
        test["line"] = static_cast<std::int64_t>(result.info->where.line);
        test["status"] = std::string(status_name(result.status));
        test["duration_ms"] = milliseconds(result.duration);
        test["assertions"] = static_cast<std::int64_t>(result.assertions);
        test["problem"] = result.problem;

        json::Value records = json::Value::array();
        for (const Assertion& record : result.records) {
            json::Value entry = json::Value::object();
            entry["outcome"] = std::string(outcome_name(record.outcome));
            entry["macro"] = std::string(record.macro_name);
            entry["expression"] = std::string(record.expression);
            entry["where"] = source(record.where);
            entry["expansion"] = record.expansion;
            entry["message"] = record.message;
            entry["context"] = record.context;
            records.push_back(std::move(entry));
        }
        test["records"] = std::move(records);

        json::Value messages = json::Value::array();
        for (const auto& [test_info, message] : messages_) {
            if (test_info != result.info) {
                continue;
            }
            json::Value entry = json::Value::object();
            entry["severity"] = message.severity == Severity::Warning ? "warning" : "info";
            entry["text"] = message.text;
            entry["where"] = source(message.where);
            messages.push_back(std::move(entry));
        }
        test["messages"] = std::move(messages);
        return test;
    }

    std::ostream& stream_;
    std::time_t started_at_;
    const TestInfo* current_ = nullptr;
    std::vector<std::pair<const TestInfo*, Message>> messages_;
    std::vector<TestResult> results_;
};

std::unique_ptr<Reporter> make_json_reporter(std::ostream& stream) {
    return std::make_unique<JsonReporter>(stream);
}

}
