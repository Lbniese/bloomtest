#pragma once

#include <bloomtest/assertions.hpp>
#include <bloomtest/location.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bloom::test::proc {

namespace detail {
struct ChildState;
}

class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Options {
    std::filesystem::path cwd;

    Options& set_env(std::string_view name, std::string_view value);
    Options& unset_env(std::string_view name);
    Options& unset_env_prefix(std::string_view prefix);
    Options& clear_environment();

    std::optional<std::chrono::milliseconds> timeout;
    std::string input;
    bool merge_stderr = false;

    std::size_t max_output = 64u * 1024u * 1024u;

    const std::vector<std::pair<std::string, std::string>>& env_overrides() const noexcept { return env_; }
    const std::vector<std::string>& env_unset() const noexcept { return unset_; }
    const std::vector<std::string>& env_unset_prefixes() const noexcept { return unset_prefixes_; }
    bool clears_environment() const noexcept { return clear_; }

private:
    std::vector<std::pair<std::string, std::string>> env_;
    std::vector<std::string> unset_;
    std::vector<std::string> unset_prefixes_;
    bool clear_ = false;
};

struct Result {
    std::vector<std::string> command;
    std::string out;
    std::string err;
    int exit_code = -1;
    int signal = 0;
    bool timed_out = false;
    bool output_truncated = false;
    std::chrono::milliseconds elapsed{};

    bool exited() const noexcept { return exit_code >= 0; }
    bool signaled() const noexcept { return signal != 0; }
    bool succeeded() const noexcept { return exited() && exit_code == 0; }

    std::string status() const;

    std::string command_line() const;

    std::string output(std::size_t limit = 4000) const;
};

Result run(const std::vector<std::string>& args, const Options& options = {});

std::optional<std::filesystem::path> find(std::string_view program);

void expect_success(const Result& result, const char* expression, const char* macro_name,
                    const SourceLocation& where, bloom::test::detail::Fatality fatality);

class Child {
public:
    static Child spawn(const std::vector<std::string>& args, const Options& options = {});

    Child() = default;
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    Child(Child&& other) noexcept;
    Child& operator=(Child&& other) noexcept;
    ~Child();

    bool valid() const noexcept { return pid_ > 0; }
    int pid() const noexcept { return pid_; }

    std::string stdout_text() const;
    std::string stderr_text() const;
    bool output_truncated() const;

    bool stdout_closed() const;
    bool stderr_closed() const;

    bool wait_for_stdout(std::string_view part, std::chrono::milliseconds timeout);
    bool wait_for_stderr(std::string_view part, std::chrono::milliseconds timeout);

    void write(std::string_view data);
    void close_stdin();

    bool running();

    void terminate(std::chrono::milliseconds grace = std::chrono::milliseconds(2000));

    void kill();

    Result wait(std::optional<std::chrono::milliseconds> timeout = std::nullopt);

private:

    bool collect();

    void finish();

    std::shared_ptr<detail::ChildState> state_;
    int pid_ = 0;
};

}

#define BLOOMTEST_REQUIRE_SUCCEEDED(expression)                                                   \
    do {                                                                                          \
        const ::bloom::test::proc::Result bloomtest_process_result_ = (expression);               \
        ::bloom::test::proc::expect_success(bloomtest_process_result_, BLOOMTEST_STRINGIFY(expression), \
            "BLOOMTEST_REQUIRE_SUCCEEDED", ::bloom::test::SourceLocation::current(),              \
            ::bloom::test::detail::Fatality::Abort);                                              \
    } while (false)

#define BLOOMTEST_CHECK_SUCCEEDED(expression)                                                     \
    do {                                                                                          \
        const ::bloom::test::proc::Result bloomtest_process_result_ = (expression);               \
        ::bloom::test::proc::expect_success(bloomtest_process_result_, BLOOMTEST_STRINGIFY(expression), \
            "BLOOMTEST_CHECK_SUCCEEDED", ::bloom::test::SourceLocation::current(),                \
            ::bloom::test::detail::Fatality::Continue);                                           \
    } while (false)
