#pragma once

#include <bloomtest/result.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace bloom::test {

enum class Severity : std::uint8_t { Info, Warning };

struct Message {
    Severity severity = Severity::Info;
    std::string text;
    SourceLocation where;
    const TestInfo* test = nullptr;
};

struct ReporterOptions {
    bool show_output = false;
    bool list_success = false;
    std::size_t durations = 0;
    bool color = false;
};

class Reporter {
public:
    virtual ~Reporter() = default;
    virtual void run_started(const RunStarted&) {}
    virtual void test_started(const TestInfo&) {}
    virtual void message(const Message&) {}
    virtual void test_ended(const TestResult&) {}
    virtual void run_ended(const RunStarted&, const Summary&, const std::vector<TestResult>&) {}
};

enum class Format : std::uint8_t { Console, Json, Junit };

constexpr std::string_view format_name(Format format) noexcept {
    switch (format) {
        case Format::Console:
            return "console";
        case Format::Json:
            return "json";
        case Format::Junit:
            return "junit";
    }
    return "unknown";
}

std::optional<Format> parse_format(std::string_view name);

std::unique_ptr<Reporter> make_reporter(Format format, std::ostream& stream, const ReporterOptions& options);

}
