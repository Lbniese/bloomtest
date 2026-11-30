#pragma once

#include <bloomtest/registry.hpp>
#include <bloomtest/reporter.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace bloom::test {

struct ReporterSpec {
    Format format = Format::Console;
    std::string path;
};

struct RunOptions {

    std::vector<std::string> filters;
    std::vector<ReporterSpec> reporters{ReporterSpec{}};

    bool list = false;
    bool list_suites = false;
    bool allow_empty = false;

    ReporterOptions reporter;

    std::optional<std::chrono::milliseconds> timeout;
    enum class Order : std::uint8_t { Lexical, Random };
    Order order = Order::Lexical;
    std::uint64_t seed = 0;
    bool stop_on_failure = false;
    bool keep_temp = false;
    bool handle_signals = true;

    std::ostream* sink = nullptr;
};

struct RunResult {
    Summary summary;
    std::vector<TestResult> results;
    int exit_code = exit_code::internal;
};

RunResult run(const RunOptions& options, Registry& registry = Registry::global(),
              const std::vector<std::unique_ptr<Reporter>>& reporters = {});

int main(int argc, char** argv);

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

const std::filesystem::path& executable_path();

const TestInfo* current_test();

}
