#pragma once

#include <bloomtest/location.hpp>
#include <bloomtest/test_info.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace bloom::test {

using Duration = std::chrono::steady_clock::duration;

enum class Status : std::uint8_t { Passed, Failed, Skipped, Errored };

constexpr std::string_view status_name(Status status) noexcept {
    switch (status) {
        case Status::Passed:
            return "passed";
        case Status::Failed:
            return "failed";
        case Status::Skipped:
            return "skipped";
        case Status::Errored:
            return "errored";
    }
    return "unknown";
}

enum class Outcome : std::uint8_t { Passed, Failed, Skipped, Unmet, Warning };

constexpr std::string_view outcome_name(Outcome outcome) noexcept {
    switch (outcome) {
        case Outcome::Passed:
            return "passed";
        case Outcome::Failed:
            return "failed";
        case Outcome::Skipped:
            return "skipped";
        case Outcome::Unmet:
            return "unmet";
        case Outcome::Warning:
            return "warning";
    }
    return "unknown";
}

struct Assertion {
    Outcome outcome = Outcome::Passed;
    const char* macro_name = "";
    const char* expression = "";
    SourceLocation where;
    std::string expansion;
    std::string message;
    std::string context;
};

struct TestResult {

    void retain_info(const TestInfo& identity) {
        identity_ = std::make_shared<const TestInfo>(identity);
        info = identity_.get();
    }

    const TestInfo* info = nullptr;
    Status status = Status::Passed;
    Duration duration{};
    std::uint64_t assertions = 0;
    std::vector<Assertion> records;
    std::string problem;

    std::uint64_t count(Outcome outcome) const noexcept;

private:
    std::shared_ptr<const TestInfo> identity_;
};

struct RunStarted {
    std::string_view executable;
    std::size_t selected = 0;
    std::uint64_t seed = 0;
};

struct Summary {
    std::size_t selected = 0;
    std::size_t passed = 0;
    std::size_t failed = 0;
    std::size_t errored = 0;
    std::size_t skipped = 0;
    Duration duration{};
    bool stopped_early = false;
    std::string stop_reason;

    constexpr std::size_t not_passed() const noexcept { return failed + errored; }
};

namespace exit_code {
    constexpr int success = 0;
    constexpr int failures = 1;
    constexpr int no_tests = 2;
    constexpr int internal = 3;
    constexpr int usage = 64;
}

}
