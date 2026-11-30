#include "cli.hpp"

#include <bloomtest/runner.hpp>
#include <bloomtest/version.hpp>

#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <unistd.h>

namespace bloom::test::detail {

namespace {

std::string_view program_name(const char* argv0) {
    const std::string_view path = argv0 != nullptr ? argv0 : "bloomtest";
    const auto slash = path.find_last_of('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

void print_help(std::string_view program) {
    std::cout << "usage: " << program << " [options] [test-spec ...]\n"
              << "\n"
              << "Runs the tests linked into this program. A test-spec is an exact id (\"suite/name\"), a\n"
              << "glob over it when it has *, ? or [set], and otherwise a substring of it.\n"
              << "\n"
              << "  -h, --help              show this text\n"
              << "  -V, --version           show the BloomTest version\n"
              << "  -l, --list              print the ids of the selected tests instead of running them\n"
              << "      --list-suites       print each suite of the selection with its test count\n"
              << "  -r, --reporter FORMAT   console (default), json or junit\n"
              << "  -o, --out FILE          write the preceding --reporter to FILE instead of standard output\n"
              << "  -s, --show-output       show the messages of passing tests\n"
              << "  -c, --success           list passing tests\n"
              << "  -v, --verbose           --show-output --success\n"
              << "      --durations [N]     list the N slowest tests at the end (default 10; off without it)\n"
              << "      --timeout SECONDS   stop the process (exit code 3) when one test runs longer\n"
              << "      --order ORDER       lexical (default) or random\n"
              << "      --seed N            shuffle seed for --order random\n"
              << "  -e, --allow-empty       succeed when no test matches\n"
              << "      --stop-on-failure   end the run at the first test that does not pass\n"
              << "      --keep-temp         keep the temporary directories of the tests\n"
              << "      --no-signals        do not name the running test when a fatal signal ends the process\n"
              << "      --color WHEN        auto (default), always or never\n"
              << "\n"
              << "Exit codes: 0 every selected test passed, 1 a test failed or errored, 2 no test matched,\n"
              << "3 harness fault, 64 invalid command line.\n";
}

[[noreturn]] void usage_error(std::string_view program, const std::string& message) {
    std::cerr << program << ": " << message << "\nRun '" << program << " --help' for the options.\n";
    std::exit(exit_code::usage);
}

template <class T>
T parse_number(std::string_view text, std::string_view program, std::string_view option) {
    T value{};
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto [past, error] = std::from_chars(begin, end, value);
    if (error != std::errc{} || past != end) {
        usage_error(program, std::string(option) + " takes a number, not '" + std::string(text) + "'");
    }
    return value;
}

std::chrono::milliseconds parse_seconds(std::string_view text, std::string_view program) {

    auto invalid = [&] {
        usage_error(program, "--timeout takes a number of seconds, not '" + std::string(text) + "'");
    };
    if (text.empty() || text.front() == '+' ||
        std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        invalid();
    }
    const std::string copy(text);
    char* past = nullptr;
    errno = 0;
    const double seconds = std::strtod(copy.c_str(), &past);
    if (errno == ERANGE || past != copy.c_str() + copy.size() || !std::isfinite(seconds) ||
        seconds < 0.0 || seconds > 1.0e12) {
        invalid();
    }
    const auto milliseconds = static_cast<long long>(seconds * 1000.0);
    return std::chrono::milliseconds{milliseconds < 1 ? 1 : milliseconds};
}

bool standard_output_is_a_terminal() {
    return ::isatty(STDOUT_FILENO) != 0;
}

bool colors_wanted(std::string_view mode, std::string_view program) {
    if (mode == "always") {
        return true;
    }
    if (mode == "never") {
        return false;
    }
    if (mode != "auto") {
        usage_error(program, "--color takes auto, always or never, not '" + std::string(mode) + "'");
    }
    if (const char* no_color = std::getenv("NO_COLOR"); no_color != nullptr && no_color[0] != '\0') {
        return false;
    }
    if (const char* term = std::getenv("TERM"); term != nullptr && std::string_view(term) == "dumb") {
        return false;
    }
    return standard_output_is_a_terminal();
}

}

int run_command_line(int argc, char** argv) {
    const std::string_view program = program_name(argc > 0 ? argv[0] : nullptr);
    RunOptions options;
    std::string color_mode = "auto";
    std::size_t durations = 0;

    std::vector<ReporterSpec> specs{ReporterSpec{}};
    std::size_t active = 0;
    bool format_set = false;

    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        const auto value = [&]() -> std::string {
            if (index + 1 >= argc) {
                usage_error(program, std::string(argument) + " needs a value");
            }
            return argv[++index];
        };
        if (argument == "-h" || argument == "--help") {
            print_help(program);
            return exit_code::success;
        }
        if (argument == "-V" || argument == "--version") {
            std::cout << "BloomTest " << BLOOMTEST_VERSION_STRING << '\n';
            return exit_code::success;
        }
        if (argument == "-l" || argument == "--list") {
            options.list = true;
        } else if (argument == "--list-suites") {
            options.list_suites = true;
        } else if (argument == "-s" || argument == "--show-output") {
            options.reporter.show_output = true;
        } else if (argument == "-c" || argument == "--success") {
            options.reporter.list_success = true;
        } else if (argument == "-v" || argument == "--verbose") {
            options.reporter.show_output = true;
            options.reporter.list_success = true;
        } else if (argument == "-r" || argument == "--reporter") {
            const std::string name = value();
            const std::optional<Format> format = parse_format(name);
            if (!format.has_value()) {
                usage_error(program, "no reporter named '" + name + "'; the formats are console, json and junit");
            }

            if (!format_set && specs[active].path.empty()) {
                specs[active].format = *format;
                format_set = true;
            } else {
                specs.push_back(ReporterSpec{*format, {}});
                active = specs.size() - 1;
            }
        } else if (argument == "-o" || argument == "--out") {
            specs[active].path = value();
            format_set = false;
        } else if (argument == "--durations") {
            durations = 10;
            if (index + 1 < argc && argv[index + 1][0] != '\0') {
                const std::string_view next = argv[index + 1];
                if (next.find_first_not_of("0123456789") == std::string_view::npos) {
                    durations = parse_number<std::size_t>(next, program, "--durations");
                    ++index;
                }
            }
        } else if (argument == "--no-durations") {
            durations = 0;
        } else if (argument == "--timeout") {
            options.timeout = parse_seconds(value(), program);
        } else if (argument == "--order") {
            const std::string order = value();
            if (order == "lexical") {
                options.order = RunOptions::Order::Lexical;
            } else if (order == "random") {
                options.order = RunOptions::Order::Random;
            } else {
                usage_error(program, "--order takes lexical or random, not '" + order + "'");
            }
        } else if (argument == "--seed") {
            options.seed = parse_number<std::uint64_t>(value(), program, "--seed");
        } else if (argument == "-e" || argument == "--allow-empty") {
            options.allow_empty = true;
        } else if (argument == "--stop-on-failure") {
            options.stop_on_failure = true;
        } else if (argument == "--keep-temp") {
            options.keep_temp = true;
        } else if (argument == "--no-signals") {
            options.handle_signals = false;
        } else if (argument == "--color") {
            color_mode = value();
        } else if (!argument.empty() && argument.front() == '-' && argument.size() > 1) {
            usage_error(program, "unknown option '" + std::string(argument) + "'");
        } else {
            options.filters.emplace_back(argument);
        }
    }
    options.reporter.durations = durations;
    const bool color = colors_wanted(color_mode, program);

    std::vector<std::unique_ptr<Reporter>> reporters;
    std::vector<std::unique_ptr<std::ostream>> streams;
    for (const ReporterSpec& spec : specs) {
        std::ostream* stream = &std::cout;
        if (!spec.path.empty()) {
            auto file = std::make_unique<std::ofstream>(spec.path, std::ios::out | std::ios::trunc);
            if (!*file) {
                usage_error(program, "cannot write " + spec.path);
            }
            stream = file.get();
            streams.push_back(std::move(file));
        }
        ReporterOptions reporter_options = options.reporter;
        reporter_options.color = color && spec.format == Format::Console && spec.path.empty();
        reporters.push_back(make_reporter(spec.format, *stream, reporter_options));
    }

    const RunResult result = run(options, Registry::global(), reporters);
    for (const auto& stream : streams) {
        stream->flush();
        if (!*stream) {
            std::fprintf(stderr, "bloomtest: cannot write reporter output\n");
            return exit_code::internal;
        }
    }
    std::cout.flush();
    std::cerr.flush();
    if (!std::cout || !std::cerr) {
        return exit_code::internal;
    }
    return result.exit_code;
}

}
