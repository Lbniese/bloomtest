#include "selftest.hpp"

#include <algorithm>
#include <csignal>

#ifndef BLOOMTEST_FIXTURE_EXECUTABLE
#error "Build the self-tests with CMake, which defines BLOOMTEST_FIXTURE_EXECUTABLE."
#endif

namespace {

using namespace bloom::test;
using namespace std::chrono_literals;

const std::vector<std::string> kFixture{BLOOMTEST_FIXTURE_EXECUTABLE};

proc::Result fixture(std::vector<std::string> arguments, proc::Options options = {}) {
    options.timeout = 60s;
    std::vector<std::string> command = kFixture;
    command.insert(command.end(), arguments.begin(), arguments.end());
    return proc::run(command, options);
}

std::vector<std::string> ids_in_order(const std::string& console) {
    std::vector<std::string> ids;
    for (const std::string& line : text::lines(console)) {
        static const char* const kLabels[] = {"PASS", "FAIL", "SKIP", "ERROR"};
        for (const char* label : kLabels) {
            if (!text::starts_with(line, std::string(label) + " ")) {
                continue;
            }
            const std::string_view rest = text::trim(line).substr(std::string(label).size() + 1);
            std::string id(text::trim(rest));
            const auto where = id.rfind("  (");
            if (where != std::string::npos) {
                id.resize(where);
            }
            if (!text::contains(id, "<")) {
                ids.push_back(id);
            }
        }
    }
    return ids;
}

const std::vector<std::string> kWholeProgram{"fail/*",      "hooks/*", "pass/*",     "prepared/*", "skip/*",
                                             "skipped-suite/*", "talk/*", "tmp/*",  "unmet/*",    "unprepared/*"};

std::optional<json::Value> parse_json(const std::string& text) {
    try {
        return json::Value::parse(text);
    } catch (const json::ParseError&) {
        return std::nullopt;
    }
}

const json::Value& test_named(const json::Value& report, std::string_view id) {
    for (const json::Value& test : report["tests"].as_array()) {
        if (test["id"].as_string() == id) {
            return test;
        }
    }
    static const json::Value none;
    return none;
}

}

BLOOMTEST("cli", "a healthy selection passes and stays quiet") {
    const proc::Result result = fixture({"pass/*"});
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(text::starts_with(result.out, "BloomTest "));
    BLOOMTEST_CHECK(text::contains(result.out, "bloomtest_fixture: 5 tests\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "5 tests: 5 passed in "));
    BLOOMTEST_CHECK(text::lines(result.out).size() == 3);
    BLOOMTEST_CHECK(result.err.empty());
}

BLOOMTEST("cli", "the whole program fails, listing every problem under its own heading") {
    const proc::Result result = fixture(kWholeProgram);
    BLOOMTEST_CHECK(result.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(text::contains(result.out, "FAIL   fail/check continues"));
    BLOOMTEST_CHECK(text::contains(result.out, "scenarios.cpp:"));
    BLOOMTEST_CHECK(text::contains(result.out, ": BLOOMTEST_CHECK(1 == 2)\n        1 == 2\n"));

    BLOOMTEST_CHECK(text::contains(result.out, "\"actual\" == \"expected\"\n        strings differ at index 0: left has 'a', "
                                          "right has 'e'"));
    BLOOMTEST_CHECK(text::contains(result.out, "        | with context\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "FAIL   fail/uncaught exception  ("));
    BLOOMTEST_CHECK(text::contains(result.out, "uncaught exception std::logic_error: escaped the test\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "SKIP   skip/optional prerequisite  ("));
    BLOOMTEST_CHECK(text::contains(result.out, ": no sample archive on this machine\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "SKIP   skip/explicit macro  ("));
    BLOOMTEST_CHECK(text::contains(result.out, ": needs build 42\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "ERROR  unmet/required prerequisite  ("));
    BLOOMTEST_CHECK(text::contains(result.out, "prerequisite unmet: no toolchain on PATH\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "FAIL   unprepared/<before-suite>"));
    BLOOMTEST_CHECK(text::contains(result.out, "ERROR  unprepared/a  ("));
    BLOOMTEST_CHECK(text::contains(result.out, "      suite setup failed: "));
    BLOOMTEST_CHECK(text::contains(result.out, "SKIP   skipped-suite/only  ("));
    BLOOMTEST_CHECK(text::contains(result.out, "      suite setup skipped: suite needs a device\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "Failed tests:\n"));
    BLOOMTEST_CHECK(text::contains(result.out, "Errored (a required prerequisite was not met):\n  unmet/required prerequisite"));
    BLOOMTEST_CHECK(text::contains(result.out,
                                    "  skip/explicit macro — needs build 42\n  skip/optional prerequisite — no "
                                    "sample archive"));

    BLOOMTEST_CHECK(ids_in_order(result.out) ==
                    std::vector<std::string>{"fail/check continues", "fail/check on another thread",
                                             "fail/require stops", "fail/uncaught exception", "skip/explicit macro",
                                             "skip/optional prerequisite", "skipped-suite/only",
                                             "talk/fails after a message", "unmet/required prerequisite", "unprepared/a",
                                             "unprepared/b"});

    std::vector<std::string> all_arguments = kWholeProgram;
    all_arguments.push_back("-c");
    const proc::Result listed = fixture(all_arguments);
    const std::vector<std::string> every = ids_in_order(listed.out);
    BLOOMTEST_CHECK(every.size() == 22);
    BLOOMTEST_CHECK(std::is_sorted(every.begin(), every.end()));
    BLOOMTEST_CHECK(text::contains(listed.out, "PASS   pass/checks hold"));
    BLOOMTEST_CHECK_FALSE(text::contains(result.out, "PASS   pass/checks hold"));
    BLOOMTEST_CHECK(result.out.find("warning: something looks off") != std::string::npos);
}

BLOOMTEST("cli", "--success lists the passing tests and --show-output their messages") {
    const proc::Result listed = fixture({"pass", "-c"});
    BLOOMTEST_REQUIRE_SUCCEEDED(listed);
    BLOOMTEST_CHECK(text::contains(listed.out, "PASS   pass/checks hold"));
    BLOOMTEST_CHECK(text::contains(listed.out, "PASS   pass/parameterized[2]"));
    BLOOMTEST_CHECK_FALSE(text::contains(listed.out, "detail 7"));
    const proc::Result shown = fixture({"talk/message", "-s"});
    BLOOMTEST_REQUIRE_SUCCEEDED(shown);
    BLOOMTEST_CHECK(text::contains(shown.out, "message: detail 7"));
}

BLOOMTEST("cli", "--list prints ids and --list-suites the suites with counts") {
    const proc::Result listed = fixture({"--list"});
    BLOOMTEST_REQUIRE_SUCCEEDED(listed);
    const std::vector<std::string> ids = text::lines(listed.out);
    BLOOMTEST_CHECK(std::is_sorted(ids.begin(), ids.end()));
    BLOOMTEST_CHECK(ids.size() == 27);
    BLOOMTEST_CHECK(std::count(ids.begin(), ids.end(), "pass/parameterized[1]") == 1);
    BLOOMTEST_CHECK(std::count(ids.begin(), ids.end(), "pass/parameterized[3]") == 1);
    BLOOMTEST_CHECK(std::count(ids.begin(), ids.end(), "crash/segfault") == 1);
    const proc::Result suites = fixture({"--list-suites"});
    BLOOMTEST_REQUIRE_SUCCEEDED(suites);
    BLOOMTEST_CHECK(text::lines(suites.out) ==
                    std::vector<std::string>{"audit-crash  1", "crash  2",   "exit  1",       "fail  4",       "hang  1",
                                             "hooks  2",   "pass  5",       "prepared  1",   "skip  2",
                                             "skipped-suite  1", "talk  3", "tmp  1", "unmet  1", "unprepared  2"});
}

BLOOMTEST("cli", "specs narrow the run") {
    const proc::Result exact = fixture({"pass/without assertions"});
    BLOOMTEST_REQUIRE_SUCCEEDED(exact);
    BLOOMTEST_CHECK(text::contains(exact.out, ": 1 test\n"));
    const proc::Result glob = fixture({"pass/*", "-c"});
    BLOOMTEST_REQUIRE_SUCCEEDED(glob);
    BLOOMTEST_CHECK(ids_in_order(glob.out) ==
                    std::vector<std::string>{"pass/checks hold", "pass/parameterized[1]", "pass/parameterized[2]",
                                             "pass/parameterized[3]", "pass/without assertions"});
    const proc::Result substring = fixture({"parameterized", "-c"});
    BLOOMTEST_REQUIRE_SUCCEEDED(substring);
    BLOOMTEST_CHECK(ids_in_order(substring.out).size() == 3);
}

BLOOMTEST("cli", "no match is exit code 2 unless --allow-empty is given") {
    const proc::Result strict = fixture({"nothing-matches-this"});
    BLOOMTEST_CHECK(strict.exit_code == exit_code::no_tests);
    BLOOMTEST_CHECK(text::contains(strict.out, "No tests matched."));
    const proc::Result allowed = fixture({"nothing-matches-this", "--allow-empty"});
    BLOOMTEST_CHECK(allowed.exit_code == exit_code::success);
    const proc::Result listed = fixture({"nothing-matches-this", "--list"});
    BLOOMTEST_CHECK(listed.exit_code == exit_code::no_tests);
    BLOOMTEST_CHECK(listed.out.empty());
}

BLOOMTEST("cli", "a bad option is a usage error and --help explains the rest") {
    const proc::Result unknown = fixture({"--no-such-option"});
    BLOOMTEST_CHECK(unknown.exit_code == exit_code::usage);
    BLOOMTEST_CHECK(text::contains(unknown.err, "unknown option '--no-such-option'"));
    BLOOMTEST_CHECK(text::contains(unknown.err, "--help"));
    const proc::Result missing = fixture({"--timeout"});
    BLOOMTEST_CHECK(missing.exit_code == exit_code::usage);
    BLOOMTEST_CHECK(text::contains(missing.err, "needs a value"));
    const proc::Result bad_time = fixture({"--timeout", "soon"});
    BLOOMTEST_CHECK(bad_time.exit_code == exit_code::usage);
    const proc::Result bad_reporter = fixture({"-r", "xml"});
    BLOOMTEST_CHECK(bad_reporter.exit_code == exit_code::usage);
    BLOOMTEST_CHECK(text::contains(bad_reporter.err, "console, json and junit"));
    const proc::Result help = fixture({"--help"});
    BLOOMTEST_REQUIRE_SUCCEEDED(help);
    BLOOMTEST_CHECK(text::contains(help.out, "usage: bloomtest_fixture [options] [test-spec ...]"));
    BLOOMTEST_CHECK(text::contains(help.out, "--reporter FORMAT"));
    BLOOMTEST_CHECK(text::contains(help.out, "Exit codes: 0 every selected test passed"));
    const proc::Result version = fixture({"--version"});
    BLOOMTEST_REQUIRE_SUCCEEDED(version);
    BLOOMTEST_CHECK(text::trim(version.out) == "BloomTest " BLOOMTEST_VERSION_STRING);
}

BLOOMTEST("cli", "--timeout stops a hanging test with exit code 3") {
    const Clock::time_point start = Clock::now();
    const proc::Result result = fixture({"--timeout", "0.5", "hang"});
    BLOOMTEST_CHECK(result.exit_code == exit_code::internal);
    BLOOMTEST_CHECK(Clock::now() - start < 30s);
    BLOOMTEST_CHECK(text::contains(result.err, "test 'hang/never returns'"));
    BLOOMTEST_CHECK(text::contains(result.err, "ran past --timeout 500 ms"));
    const proc::Result fast = fixture({"--timeout", "5", "pass"});
    BLOOMTEST_CHECK(fast.exit_code == exit_code::success);
}

BLOOMTEST("cli", "a segfault names the running test and still kills the process") {
    proc::Options options;
    options.set_env("ASAN_OPTIONS", "handle_segv=0:handle_abort=0:handle_sigill=0:handle_sigfpe=0:abort_on_error=1");
    options.set_env("UBSAN_OPTIONS", "halt_on_error=1");
    const proc::Result segfault = fixture({"crash/segfault"}, options);
    BLOOMTEST_CHECK(segfault.signaled());
    BLOOMTEST_CHECK(segfault.signal == SIGSEGV);
    BLOOMTEST_CHECK(text::contains(segfault.err,
                                   "bloomtest: fatal signal SIGSEGV while running test 'crash/segfault'"));
    BLOOMTEST_CHECK(text::starts_with(segfault.out, "BloomTest "));
}

BLOOMTEST("cli", "--stop-on-failure ends the run at the first failure") {
    const proc::Result result = fixture({"--stop-on-failure", "-c", "fail/*", "pass/*", "skip/*"});
    BLOOMTEST_CHECK(result.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(text::contains(result.out, "FAIL   fail/check continues"));
    BLOOMTEST_CHECK(text::contains(result.out, "Stopped early: fail/check continues did not pass"));
    BLOOMTEST_CHECK(text::contains(result.out, "1 of 11 tests: 0 passed, 1 failed in "));
    BLOOMTEST_CHECK_FALSE(text::contains(result.out, "fail/uncaught exception"));
    BLOOMTEST_CHECK_FALSE(text::contains(result.out, "pass/checks hold"));
}

BLOOMTEST("cli", "--order random follows its seed") {
    const std::vector<std::string> selection{"-c",     "pass/*", "talk/*", "hooks/*", "prepared/*",
                                             "tmp/*",  "unmet/*", "skip/*", "skipped-suite/*", "unprepared/*"};
    const auto shuffled = [&](const char* seed) {
        std::vector<std::string> arguments = {"--order", "random", "--seed", seed};
        arguments.insert(arguments.end(), selection.begin(), selection.end());
        return fixture(arguments);
    };
    const proc::Result first = shuffled("4");
    const proc::Result again = shuffled("4");
    const proc::Result other = shuffled("5");
    BLOOMTEST_CHECK(first.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(text::contains(first.out, "(random order, seed 4)"));
    BLOOMTEST_REQUIRE(ids_in_order(first.out).size() == 18);
    BLOOMTEST_CHECK(ids_in_order(first.out) == ids_in_order(again.out));
    BLOOMTEST_CHECK(ids_in_order(first.out) != ids_in_order(other.out));
    BLOOMTEST_CHECK(text::contains(other.out, "seed 5"));
    BLOOMTEST_CHECK_FALSE(std::is_sorted(ids_in_order(first.out).begin(), ids_in_order(first.out).end()));
}

BLOOMTEST("cli", "colors follow --color") {
    const proc::Result never = fixture({"pass", "--color", "never"});
    BLOOMTEST_REQUIRE_SUCCEEDED(never);
    BLOOMTEST_CHECK_FALSE(text::contains(never.out, "\033["));
    const proc::Result always = fixture({"fail/check continues", "--color", "always"});
    BLOOMTEST_CHECK(text::contains(always.out, "\033[1m\033[31mFAIL  \033[0m fail/check continues"));
    BLOOMTEST_CHECK(text::contains(always.out, "\033[0m"));
    const proc::Result bad = fixture({"--color", "sometimes"});
    BLOOMTEST_CHECK(bad.exit_code == exit_code::usage);
}

BLOOMTEST("cli", "--durations lists the slowest tests") {
    const proc::Result result = fixture({"pass", "--durations", "2"});
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(text::contains(result.out, "Slowest tests:\n"));
    BLOOMTEST_CHECK(text::lines(result.out.substr(result.out.find("Slowest tests") + 15)).size() >= 2);
    const proc::Result off = fixture({"pass", "--no-durations"});
    BLOOMTEST_REQUIRE_SUCCEEDED(off);
    BLOOMTEST_CHECK_FALSE(text::contains(off.out, "Slowest tests"));
}

BLOOMTEST("cli", "--reporter json writes a document with the run's shape") {
    const proc::Result result = fixture({"pass/*", "fail/*", "-r", "json"});
    BLOOMTEST_CHECK(result.exit_code == exit_code::failures);
    const auto report = parse_json(result.out);
    BLOOMTEST_REQUIRE(report.has_value());
    BLOOMTEST_CHECK((*report)["framework"]["name"] == "BloomTest");
    BLOOMTEST_CHECK((*report)["framework"]["version"] == BLOOMTEST_VERSION_STRING);
    BLOOMTEST_CHECK(text::ends_with((*report)["executable"].as_string(), "bloomtest_fixture"));
    BLOOMTEST_CHECK((*report)["summary"]["selected"] == 9);
    BLOOMTEST_CHECK((*report)["summary"]["passed"] == 5);
    BLOOMTEST_CHECK((*report)["summary"]["failed"] == 4);
    BLOOMTEST_CHECK((*report)["tests"].size() == 9);
    BLOOMTEST_CHECK(test_named(*report, "fail/check on another thread")["status"] == "failed");
    BLOOMTEST_CHECK(test_named(*report, "fail/check on another thread")["records"][0]["expansion"] == "1 == 2");
    BLOOMTEST_CHECK(test_named(*report, "fail/check continues")["records"][2]["context"] == "with context");
    BLOOMTEST_CHECK(test_named(*report, "pass/checks hold")["assertions"] == 3);
}

BLOOMTEST("cli", "--out sends a reporter to a file and leaves standard output alone") {
    const fs::Path xml = tmp_dir() / "report.xml";
    const fs::Path log = tmp_dir() / "report.log";
    const proc::Result result =
        fixture({"pass", "-r", "console", "-o", log.string(), "-r", "junit", "-o", xml.string()});
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out.empty());
    BLOOMTEST_CHECK(text::contains(fs::read(log), "5 tests: 5 passed"));
    const std::string junit = fs::read(xml);
    BLOOMTEST_CHECK(text::starts_with(junit, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
    BLOOMTEST_CHECK(text::contains(junit, "tests=\"5\" failures=\"0\" errors=\"0\" skipped=\"0\""));
    BLOOMTEST_CHECK(std::count(junit.begin(), junit.end(), '<') >= 8);
    const proc::Result bad = fixture({"pass", "-o", (tmp_dir() / "missing" / "x.txt").string()});
    BLOOMTEST_CHECK(bad.exit_code == exit_code::usage);
}

BLOOMTEST("cli", "the temporary directory of a test is removed unless --keep-temp is given") {
    const proc::Result removed = fixture({"tmp", "-s"});
    BLOOMTEST_REQUIRE_SUCCEEDED(removed);
    const std::string marker = "tmpdir=";
    const auto at = removed.out.find(marker);
    BLOOMTEST_REQUIRE(at != std::string::npos);
    const std::string path = text::lines(removed.out.substr(at + marker.size())).front();
    BLOOMTEST_CHECK_FALSE(path.empty());
    BLOOMTEST_CHECK_FALSE(fs::exists(path));
    const proc::Result kept = fixture({"tmp", "-s", "--keep-temp"});
    BLOOMTEST_REQUIRE_SUCCEEDED(kept);
    const auto kept_at = kept.out.find(marker);
    BLOOMTEST_REQUIRE(kept_at != std::string::npos);
    const std::string kept_path = text::lines(kept.out.substr(kept_at + marker.size())).front();
    BLOOMTEST_CHECK(fs::is_directory(kept_path));
    BLOOMTEST_CHECK(fs::exists(kept_path + "/leftover.txt"));
    fs::remove(kept_path);
}

BLOOMTEST("cli", "suite hooks run around their tests in a real process") {
    const proc::Result result = fixture({"hooks/*", "prepared/*", "-c"});
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(ids_in_order(result.out) == std::vector<std::string>{"hooks/first", "hooks/second", "prepared/runs after setup"});
    BLOOMTEST_CHECK(text::contains(result.out, "prepared/runs after setup"));
}

BLOOMTEST("cli", "a test that calls exit() takes the process with it, as it would in any program") {
    const proc::Result result = fixture({"exit/exits the process", "pass"});
    BLOOMTEST_CHECK(result.exit_code == 9);
}

BLOOMTEST("cli", "duplicate ids and a failing init hook are harness faults") {
    proc::Options duplicate;
    duplicate.set_env("BLOOMTEST_FIXTURE_DUPLICATE", "1");
    const proc::Result twice = fixture({"pass"}, duplicate);
    BLOOMTEST_CHECK(twice.exit_code == exit_code::internal);
    BLOOMTEST_CHECK(text::contains(twice.err, "registered twice:\n  fixture/dup\n"));
    BLOOMTEST_CHECK(twice.out.empty());
    proc::Options broken;
    broken.set_env("BLOOMTEST_FIXTURE_INIT_FAIL", "1");
    const proc::Result init = fixture({"pass"}, broken);
    BLOOMTEST_CHECK(init.exit_code == exit_code::internal);
    BLOOMTEST_CHECK(text::contains(init.err, "BLOOMTEST_INIT hook raised std::runtime_error: cannot generate tests"));
}

BLOOMTEST("cli", "--no-signals leaves fatal signals to the operating system") {
    proc::Options options;
    options.set_env("ASAN_OPTIONS", "handle_segv=0:handle_abort=0:handle_sigill=0:handle_sigfpe=0:abort_on_error=1");
    const proc::Result result = fixture({"crash/abort", "--no-signals"}, options);
    BLOOMTEST_CHECK(result.signaled());
    BLOOMTEST_CHECK_FALSE(text::contains(result.err, "bloomtest: fatal signal"));
}
