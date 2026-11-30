#include "selftest.hpp"

#include <algorithm>
#include <optional>

using namespace std::chrono_literals;

namespace parameter_identity_tests {
struct Complex {
    int value;
};
struct Named {
    const char* label;
};
enum class Mode { disabled = 2, enabled = 7 };
}

template <>
struct bloom::test::NameOf<parameter_identity_tests::Named> {
    static std::string name(const parameter_identity_tests::Named& value) { return value.label; }
};

namespace {

using namespace bloom::test;

using Names = std::vector<std::pair<std::string, std::string>>;

void passing(selftest::Scratch& scratch, std::initializer_list<std::pair<std::string_view, std::string_view>> names) {
    for (const auto& [suite, name] : names) {
        scratch.add(suite, name, [] {});
    }
}

void passing(selftest::Scratch& scratch, const Names& names) {
    for (const auto& [suite, name] : names) {
        scratch.add(suite, name, [] {});
    }
}

std::vector<std::string> selected_with(const Names& names, std::vector<std::string> specs) {
    selftest::Scratch scratch;
    passing(scratch, names);
    return selftest::ids_of(selftest::run_scratch(
        scratch, [&](RunOptions& options) { options.filters = std::move(specs); }));
}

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

BLOOMTEST("runner", "tests run in the lexical order of their ids") {
    selftest::Scratch scratch;
    scratch.add("b", "second", [] {});
    scratch.add("a", "last", [] {});
    scratch.add("a", "first", [] {});
    scratch.add("", "bare", [] {});
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::success);

    BLOOMTEST_CHECK(selftest::ids_of(ran) ==
                    std::vector<std::string>{"a/first", "a/last", "b/second", "bare"});
    BLOOMTEST_CHECK(ran.run.summary.selected == 4);
    BLOOMTEST_CHECK(ran.run.summary.passed == 4);
    BLOOMTEST_CHECK(ran.run.summary.not_passed() == 0);
    BLOOMTEST_CHECK(ran.run.summary.skipped == 0);
    BLOOMTEST_CHECK_FALSE(ran.run.summary.stopped_early);
}

BLOOMTEST("runner", "a passing run prints a header and one totals line") {
    selftest::Scratch scratch;
    passing(scratch, {{"quiet", "passes"}});
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(text::starts_with(ran.console, "BloomTest "));
    BLOOMTEST_CHECK(text::contains(ran.console, ": 1 test\n"));
    BLOOMTEST_CHECK(text::contains(ran.console, "1 test: 1 passed in "));
    BLOOMTEST_CHECK_FALSE(text::contains(ran.console, "PASS"));
    BLOOMTEST_CHECK(text::lines(ran.console).size() == 3);
}

BLOOMTEST("runner", "specs select by exact id, by glob and by substring") {
    const Names names{{"alpha", "one"},   {"alpha", "two"}, {"beta", "one"},
                      {"gamma", "none"},  {"values", "case[3]"}};
    BLOOMTEST_CHECK(selected_with(names, {"beta/one"}) == std::vector<std::string>{"beta/one"});
    BLOOMTEST_CHECK(selected_with(names, {"alpha/*"}) == std::vector<std::string>{"alpha/one", "alpha/two"});
    BLOOMTEST_CHECK(selected_with(names, {"*/one"}) == std::vector<std::string>{"alpha/one", "beta/one"});

    BLOOMTEST_CHECK(selected_with(names, {"one"}) ==
                    std::vector<std::string>{"alpha/one", "beta/one", "gamma/none"});
    BLOOMTEST_CHECK(selected_with(names, {"/one"}) == std::vector<std::string>{"alpha/one", "beta/one"});
    BLOOMTEST_CHECK(selected_with(names, {"alpha"}) == std::vector<std::string>{"alpha/one", "alpha/two"});
    BLOOMTEST_CHECK(selected_with(names, {"values/case[3]"}) == std::vector<std::string>{"values/case[3]"});
    BLOOMTEST_CHECK(selected_with(names, {"gamma/none", "alpha/two"}) ==
                    std::vector<std::string>{"alpha/two", "gamma/none"});
    BLOOMTEST_CHECK(selected_with(names, {"nomatch"}).empty());
    BLOOMTEST_CHECK(selected_with(names, {"al[ep]ha/one"}) == std::vector<std::string>{"alpha/one"});
    BLOOMTEST_CHECK(selected_with(names, {"values/case[4]"}).empty());
    BLOOMTEST_CHECK(selected_with(names, {}) ==
                    std::vector<std::string>{"alpha/one", "alpha/two", "beta/one", "gamma/none", "values/case[3]"});
}

BLOOMTEST("runner", "list prints the selected ids, list-suites the suites with counts") {
    selftest::Scratch scratch;
    passing(scratch, {{"beta", "x"}, {"alpha", "y"}, {"alpha", "z"}});
    const selftest::Ran listed = selftest::run_scratch(scratch, [](RunOptions& options) { options.list = true; });
    BLOOMTEST_CHECK(text::lines(listed.console) == std::vector<std::string>{"alpha/y", "alpha/z", "beta/x"});
    BLOOMTEST_CHECK(listed.run.exit_code == exit_code::success);
    BLOOMTEST_CHECK(listed.json.empty());
    const selftest::Ran suites =
        selftest::run_scratch(scratch, [](RunOptions& options) { options.list_suites = true; });
    BLOOMTEST_CHECK(text::lines(suites.console) == std::vector<std::string>{"alpha  2", "beta  1"});
    const selftest::Ran none = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.list = true;
        options.filters = {"nowhere"};
    });
    BLOOMTEST_CHECK(none.run.exit_code == exit_code::no_tests);
}

BLOOMTEST("runner", "a selection without tests fails unless empty runs are allowed") {
    selftest::Scratch scratch;
    passing(scratch, {{"a", "one"}});
    const selftest::Ran strict =
        selftest::run_scratch(scratch, [](RunOptions& options) { options.filters = {"zzz"}; });
    BLOOMTEST_CHECK(strict.run.exit_code == exit_code::no_tests);
    BLOOMTEST_CHECK(text::contains(strict.console, "No tests matched."));
    BLOOMTEST_CHECK(text::contains(strict.console, "0 tests: 0 passed"));
    const selftest::Ran allowed = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.filters = {"zzz"};
        options.allow_empty = true;
    });
    BLOOMTEST_CHECK(allowed.run.exit_code == exit_code::success);
}

BLOOMTEST("runner", "random order repeats for a seed and differs across seeds") {
    Names names;
    for (int index = 0; index < 12; ++index) {
        names.emplace_back("order", "test" + std::to_string(index));
    }
    const auto order_for = [&](std::uint64_t seed) {
        selftest::Scratch scratch;
        passing(scratch, names);
        return selftest::ids_of(selftest::run_scratch(scratch, [&](RunOptions& options) {
            options.order = RunOptions::Order::Random;
            options.seed = seed;
        }));
    };
    const std::vector<std::string> first = order_for(7);
    BLOOMTEST_CHECK(first == order_for(7));
    BLOOMTEST_CHECK(first != order_for(8));
    BLOOMTEST_CHECK_FALSE(std::is_sorted(first.begin(), first.end()));
    selftest::Scratch scratch;
    passing(scratch, names);
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.order = RunOptions::Order::Random;
        options.seed = 11;
    });
    BLOOMTEST_CHECK(text::contains(ran.console, "(random order, seed 11)"));
}

BLOOMTEST("runner", "each kind of outcome is counted and reported") {
    selftest::Scratch scratch;
    scratch.add("outcomes", "aborts", [] { BLOOMTEST_REQUIRE(false); });
    scratch.add("outcomes", "fails", [] { BLOOMTEST_CHECK(1 == 2); });
    scratch.add("outcomes", "passes", [] { BLOOMTEST_CHECK(true); });
    scratch.add("outcomes", "skips", [] { skip("optional"); });
    scratch.add("outcomes", "throws", [] { throw std::runtime_error("surprise"); });
    scratch.add("outcomes", "unmet", [] { unmet("required"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    const Summary& summary = ran.run.summary;
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(summary.selected == 6);
    BLOOMTEST_CHECK(summary.passed == 1);
    BLOOMTEST_CHECK(summary.failed == 3);
    BLOOMTEST_CHECK(summary.errored == 1);
    BLOOMTEST_CHECK(summary.skipped == 1);
    BLOOMTEST_CHECK(summary.not_passed() == 4);
    BLOOMTEST_CHECK(ran.run.results.size() == 6);
    BLOOMTEST_CHECK(ran.run.results[0].status == Status::Failed);
    BLOOMTEST_CHECK(ran.run.results[2].status == Status::Passed);
    BLOOMTEST_CHECK(ran.run.results[3].status == Status::Skipped);
    BLOOMTEST_CHECK(ran.run.results[4].status == Status::Failed);
    BLOOMTEST_CHECK(ran.run.results[5].status == Status::Errored);
    BLOOMTEST_CHECK(text::contains(ran.console, "6 tests: 1 passed, 3 failed, 1 errored, 1 skipped in "));
    BLOOMTEST_CHECK(text::contains(ran.console, "FAIL   outcomes/aborts"));
    BLOOMTEST_CHECK(text::contains(ran.console, "SKIP   outcomes/skips"));
    BLOOMTEST_CHECK(text::contains(ran.console, ": optional\n"));
    BLOOMTEST_CHECK(text::contains(ran.console, "FAIL   outcomes/throws"));
    BLOOMTEST_CHECK(text::contains(ran.console, "uncaught exception std::runtime_error: surprise"));
    BLOOMTEST_CHECK(text::contains(ran.console, "ERROR  outcomes/unmet"));
    BLOOMTEST_CHECK(text::contains(ran.console, "prerequisite unmet: required"));
    BLOOMTEST_CHECK(text::contains(ran.console, "Failed tests:\n  outcomes/aborts"));
    BLOOMTEST_CHECK(text::contains(ran.console, "\n  outcomes/fails"));
    BLOOMTEST_CHECK(text::contains(ran.console, "\n  outcomes/throws"));
    BLOOMTEST_CHECK(text::contains(ran.console, "Errored (a required prerequisite was not met):\n  outcomes/unmet — required\n"));
    BLOOMTEST_CHECK(text::contains(ran.console, "Skipped (optional prerequisites absent):\n  outcomes/skips — optional\n"));
}

BLOOMTEST("runner", "a failure is printed in full where it happened") {
    selftest::Scratch scratch;
    scratch.add("report", "decomposes", [] {
        BLOOMTEST_INFO("attempt " << 2);
        const int actual = 2;
        BLOOMTEST_REQUIRE(actual == 3);
    });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(text::contains(ran.console, "FAIL   report/decomposes"));
    BLOOMTEST_CHECK(text::contains(ran.console, ": BLOOMTEST_REQUIRE(actual == 3)\n        2 == 3\n"));
    BLOOMTEST_CHECK(text::contains(ran.console, "        | attempt 2\n"));
    BLOOMTEST_CHECK(text::contains(ran.console, "runner_tests.cpp:"));
}

BLOOMTEST("runner", "messages are shown with failures and, on request, with passes") {
    selftest::Scratch scratch;
    scratch.add("talk", "fails", [] {
        BLOOMTEST_MESSAGE("explains the failure");
        BLOOMTEST_CHECK(false);
    });
    scratch.add("talk", "quiet", [] { BLOOMTEST_MESSAGE("only when asked"); });
    scratch.add("talk", "warns", [] { BLOOMTEST_WARN("watch out"); });
    const selftest::Ran quiet = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK_FALSE(text::contains(quiet.console, "only when asked"));
    BLOOMTEST_CHECK(text::contains(quiet.console, "warning: watch out"));
    BLOOMTEST_CHECK(text::contains(quiet.console, "message: explains the failure"));
    BLOOMTEST_CHECK_FALSE(text::contains(quiet.console, "PASS   talk/quiet"));
    const selftest::Ran verbose = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.reporter.show_output = true;
        options.reporter.list_success = true;
    });
    BLOOMTEST_CHECK(text::contains(verbose.console, "PASS   talk/quiet"));
    BLOOMTEST_CHECK(text::contains(verbose.console, "message: only when asked"));
}

BLOOMTEST("runner", "the slowest tests are listed when asked") {
    selftest::Scratch scratch;
    scratch.add("timing", "quick", [] {});
    scratch.add("timing", "slow", [] { sleep_for(60ms); });
    const selftest::Ran plain = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.reporter.durations = 0;
    });
    BLOOMTEST_CHECK_FALSE(text::contains(plain.console, "Slowest tests"));
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.reporter.durations = 1;
    });
    const std::string tail = ran.console.substr(ran.console.find("Slowest tests:\n"));
    BLOOMTEST_CHECK(text::contains(tail, "timing/slow"));
    BLOOMTEST_CHECK_FALSE(text::contains(tail, "timing/quick"));
}

BLOOMTEST("runner", "stop on failure ends the run and names the test") {
    std::vector<std::string> visited;
    selftest::Scratch scratch;
    const auto visit = [&visited](const char* name) {
        visited.emplace_back(name);
        if (name[0] == 'b') {
            BLOOMTEST_REQUIRE(false);
        }
    };
    scratch.add("stop", "a", [&visit] { visit("a"); });
    scratch.add("stop", "b", [&visit] { visit("b"); });
    scratch.add("stop", "c", [&visit] { visit("c"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.stop_on_failure = true;
    });
    BLOOMTEST_CHECK((visited == std::vector<std::string>{"a", "b"}));
    BLOOMTEST_CHECK(selftest::ids_of(ran) == std::vector<std::string>{"stop/a", "stop/b"});
    BLOOMTEST_CHECK(ran.run.summary.stopped_early);
    BLOOMTEST_CHECK(ran.run.summary.stop_reason == "stop/b did not pass");
    BLOOMTEST_CHECK(text::contains(ran.console, "Stopped early: stop/b did not pass"));
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
}

BLOOMTEST("runner", "a skipped test does not stop a run that stops on failure") {
    selftest::Scratch scratch;
    scratch.add("stop", "a", [] { skip("optional"); });
    scratch.add("stop", "b", [] {});
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.stop_on_failure = true;
    });
    BLOOMTEST_CHECK(ran.run.summary.selected == 2);
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::success);
}

BLOOMTEST("runner", "suite hooks surround the selected tests of their suite") {
    std::vector<std::string> events;
    selftest::Scratch scratch;
    const auto note = [&events](std::string what) { events.push_back(std::move(what)); };
    scratch.add("other", "solo", [&note] { note("solo"); });
    scratch.add("suited", "one", [&note] { note("one"); });
    scratch.add("suited", "two", [&note] { note("two"); });
    scratch.registry.add_before_suite("suited", [&note] { note("before"); });
    scratch.registry.add_after_suite("suited", [&note] { note("after"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});

    BLOOMTEST_CHECK((events == std::vector<std::string>{"solo", "before", "one", "two", "after"}));
    BLOOMTEST_CHECK(ran.run.summary.selected == 3);
    BLOOMTEST_CHECK(ran.run.summary.passed == 3);
    BLOOMTEST_CHECK(ran.run.results.size() == 5);
    BLOOMTEST_CHECK(ran.run.results[0].info->id == "other/solo");
    BLOOMTEST_CHECK(ran.run.results[1].info->id == "suited/<before-suite>");
    BLOOMTEST_CHECK(ran.run.results[1].status == Status::Passed);
    BLOOMTEST_CHECK(ran.run.results[4].info->id == "suited/<after-suite>");
    BLOOMTEST_CHECK(ran.junit.find("classname=\"suited\" name=\"&lt;before-suite&gt;\"") != std::string::npos);
    BLOOMTEST_CHECK(test_named(parse_json(ran.json).value_or(json::Value()), "suited/<after-suite>")["status"] ==
                    "passed");
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::success);
    BLOOMTEST_CHECK_FALSE(text::contains(ran.console, "before-suite"));

    events.clear();
    const selftest::Ran filtered =
        selftest::run_scratch(scratch, [](RunOptions& options) { options.filters = {"suited/two"}; });
    BLOOMTEST_CHECK((events == std::vector<std::string>{"before", "two", "after"}));
    BLOOMTEST_CHECK(filtered.run.summary.selected == 1);
}

BLOOMTEST("runner", "a before hook that fails marks the suite's tests as errored") {
    int run = 0;
    selftest::Scratch scratch;
    scratch.add("broken", "either", [&run] { ++run; });
    scratch.add("broken", "never", [&run] { ++run; });
    scratch.registry.add_before_suite("broken", [] {
        BLOOMTEST_INFO("setup is impossible");
        BLOOMTEST_REQUIRE(1 == 2);
    });
    scratch.registry.add_after_suite("broken", [] {
        BLOOMTEST_INFO("teardown still runs");
        BLOOMTEST_CHECK(false);
    });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(run == 0);
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(ran.run.results.size() == 4);
    BLOOMTEST_CHECK(ran.run.results[0].info->id == "broken/<before-suite>");
    BLOOMTEST_CHECK(ran.run.results[0].status == Status::Failed);
    BLOOMTEST_CHECK(ran.run.results[1].status == Status::Errored);
    BLOOMTEST_CHECK(ran.run.results[1].problem == "suite setup failed: setup is impossible");
    BLOOMTEST_CHECK(ran.run.results[2].status == Status::Errored);
    BLOOMTEST_CHECK(ran.run.results[3].info->id == "broken/<after-suite>");
    BLOOMTEST_CHECK(ran.run.results[3].status == Status::Failed);
    BLOOMTEST_CHECK(ran.run.summary.selected == 2);
    BLOOMTEST_CHECK(ran.run.summary.errored == 2);
    BLOOMTEST_CHECK(ran.run.summary.failed == 2);
    BLOOMTEST_CHECK(text::contains(ran.console, "FAIL   broken/<before-suite>"));
    BLOOMTEST_CHECK(text::contains(ran.console, "ERROR  broken/never"));
    BLOOMTEST_CHECK(text::contains(ran.console, "suite setup failed: setup is impossible"));
    BLOOMTEST_CHECK(text::contains(ran.console, "teardown still runs"));
}

BLOOMTEST("runner", "a before hook that raises fails the suite like a failing one") {
    int run = 0;
    selftest::Scratch scratch;
    scratch.add("raised", "test", [&run] { ++run; });
    scratch.registry.add_before_suite("raised", [] { throw std::logic_error("cannot prepare"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(run == 0);
    BLOOMTEST_CHECK(ran.run.results[0].status == Status::Failed);
    BLOOMTEST_CHECK(ran.run.results[1].status == Status::Errored);
    BLOOMTEST_CHECK(ran.run.results[1].problem == "suite setup failed: the test raised std::logic_error: cannot prepare");
    BLOOMTEST_CHECK(text::contains(ran.console, "uncaught exception std::logic_error: cannot prepare"));
}

BLOOMTEST("runner", "a before hook that skips skips the suite, and unmet errors it") {
    int run = 0;
    selftest::Scratch scratch;
    scratch.add("optional", "a", [&run] { ++run; });
    scratch.add("optional", "b", [&run] { ++run; });
    scratch.add("required", "c", [&run] { ++run; });
    scratch.registry.add_before_suite("optional", [] { skip("no device"); });
    scratch.registry.add_before_suite("required", [] { unmet("no toolchain"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(run == 0);
    BLOOMTEST_CHECK(ran.run.results[0].info->id == "optional/<before-suite>");
    BLOOMTEST_CHECK(ran.run.results[0].status == Status::Skipped);
    BLOOMTEST_CHECK(ran.run.results[1].status == Status::Skipped);
    BLOOMTEST_CHECK(ran.run.results[1].problem == "suite setup skipped: no device");
    BLOOMTEST_CHECK(ran.run.results[2].status == Status::Skipped);
    BLOOMTEST_CHECK(ran.run.results[3].info->id == "required/<before-suite>");
    BLOOMTEST_CHECK(ran.run.results[3].status == Status::Errored);
    BLOOMTEST_CHECK(ran.run.results[4].status == Status::Errored);
    BLOOMTEST_CHECK(ran.run.results[4].problem == "suite setup failed: no toolchain");

    BLOOMTEST_CHECK(ran.run.summary.skipped == 3);
    BLOOMTEST_CHECK(ran.run.summary.errored == 2);
    BLOOMTEST_CHECK(ran.run.summary.selected == 3);
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
}

BLOOMTEST("runner", "an after hook that fails counts against the run") {
    selftest::Scratch scratch;
    scratch.add("cleanup", "test", [] {});
    scratch.registry.add_after_suite("cleanup", [] { BLOOMTEST_CHECK(false); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(ran.run.summary.passed == 1);
    BLOOMTEST_CHECK(ran.run.summary.failed == 1);
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::failures);
    BLOOMTEST_CHECK(ran.run.results.back().info->id == "cleanup/<after-suite>");
    BLOOMTEST_CHECK(text::contains(ran.console, "Failed tests:\n  cleanup/<after-suite>"));
}

BLOOMTEST("runner", "a stopped run still runs the teardown of its suite") {
    std::vector<std::string> events;
    selftest::Scratch scratch;
    scratch.add("torn", "a", [] { BLOOMTEST_REQUIRE(false); });
    scratch.add("torn", "b", [&events] { events.emplace_back("b"); });
    scratch.registry.add_after_suite("torn", [&events] { events.emplace_back("after"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions& options) {
        options.stop_on_failure = true;
    });
    BLOOMTEST_CHECK((events == std::vector<std::string>{"after"}));
    BLOOMTEST_CHECK(ran.run.summary.stopped_early);
}

BLOOMTEST("runner", "suite hooks wrap their tests whatever the order") {
    std::vector<std::string> events;
    selftest::Scratch scratch;
    for (const char* name : {"a", "b", "c", "d"}) {
        scratch.add("mixed", name, [&events, name] { events.emplace_back(name); });
        scratch.add(std::string("zzz-") + name, "other", [] {});
    }
    scratch.registry.add_before_suite("mixed", [&events] { events.emplace_back("before"); });
    scratch.registry.add_after_suite("mixed", [&events] { events.emplace_back("after"); });
    static_cast<void>(selftest::run_scratch(scratch, [](RunOptions& options) {
        options.order = RunOptions::Order::Random;
        options.seed = 3;
    }));
    BLOOMTEST_REQUIRE(events.size() == 6);
    BLOOMTEST_CHECK(events.front() == "before");
    BLOOMTEST_CHECK(events.back() == "after");
}

BLOOMTEST("runner", "an init hook registers tests that every mode sees") {
    selftest::Scratch scratch;
    scratch.add("static", "compiled", [] {});
    scratch.registry.add_init([&scratch] {
        scratch.add("dynamic", "generated-1", [] {});
        scratch.add("dynamic", "generated-2", [] {});
    });
    const selftest::Ran listed =
        selftest::run_scratch(scratch, [](RunOptions& options) { options.list = true; });
    BLOOMTEST_CHECK(text::lines(listed.console) ==
                    std::vector<std::string>{"dynamic/generated-1", "dynamic/generated-2", "static/compiled"});
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(ran.run.summary.selected == 3);
}

BLOOMTEST("runner", "an init hook that raises stops the run as a harness fault") {
    selftest::Scratch scratch;
    scratch.add("any", "test", [] {});
    int attempts = 0;
    scratch.registry.add_init([&attempts] {
        ++attempts;
        throw std::runtime_error("cannot generate");
    });
    const selftest::Ran first = selftest::run_scratch(scratch, [](RunOptions&) {});
    const selftest::Ran second = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(first.run.exit_code == exit_code::internal);
    BLOOMTEST_CHECK(second.run.exit_code == exit_code::internal);
    BLOOMTEST_CHECK(first.run.results.empty());
    BLOOMTEST_CHECK(second.run.results.empty());
    BLOOMTEST_CHECK(attempts == 1);
}

BLOOMTEST("runner", "duplicate ids refuse to run") {
    selftest::Scratch scratch;
    scratch.add("dup", "fine", [] {});
    scratch.add("dup", "same", [] {});
    scratch.add("dup", "same", [] {});
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(ran.run.exit_code == exit_code::internal);
    BLOOMTEST_CHECK(ran.run.results.empty());
    BLOOMTEST_CHECK(ran.console.empty());
}

BLOOMTEST("runner", "a run inside a test leaves the outer test's assertions alone") {

    const selftest::Captured captured = selftest::capture([] { BLOOMTEST_CHECK(true); });
    BLOOMTEST_CHECK(captured.result.status == Status::Passed);
    BLOOMTEST_CHECK(captured.result.assertions == 1);
    BLOOMTEST_CHECK(true);
}

BLOOMTEST("runner", "the current test is known inside a test and its temporary directory is cleaned") {
    fs::Path directory;
    std::string seen;
    const std::string own_id = "runner/the current test is known inside a test and its temporary directory is cleaned";
    BLOOMTEST_REQUIRE(current_test() != nullptr);
    BLOOMTEST_CHECK(current_test()->id == own_id);
    selftest::Scratch scratch;
    scratch.add("where", "am-i", [&] {
        seen = current_test()->id;
        directory = tmp_dir();
        fs::write(directory / "leftover.txt", "x");
    });
    selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(seen == "where/am-i");
    BLOOMTEST_CHECK_FALSE(fs::exists(directory));
    BLOOMTEST_CHECK(current_test()->id == own_id);
    selftest::Scratch kept;
    kept.add("where", "kept", [&] { directory = tmp_dir(); });
    static_cast<void>(selftest::run_scratch(kept, [](RunOptions& options) { options.keep_temp = true; }));
    BLOOMTEST_CHECK(fs::is_directory(directory));
    fs::remove(directory);
}

BLOOMTEST("runner", "the json reporter describes the run") {
    selftest::Scratch scratch;
    scratch.add("json", "fails", [] {
        BLOOMTEST_INFO("why");
        BLOOMTEST_CHECK(1 == 2);
    });
    scratch.add("json", "needs", [] { unmet("tool"); });
    scratch.add("json", "passes", [] { BLOOMTEST_CHECK(true); });
    scratch.add("json", "skips", [] { skip("later"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    const auto report = parse_json(ran.json);
    BLOOMTEST_REQUIRE(report.has_value());
    BLOOMTEST_CHECK((*report)["framework"]["name"] == "BloomTest");
    BLOOMTEST_CHECK((*report)["framework"]["version"] == BLOOMTEST_VERSION_STRING);
    BLOOMTEST_CHECK(text::ends_with((*report)["executable"].as_string(), "bloomtest"));
    BLOOMTEST_CHECK(text::ends_with((*report)["started"].as_string(), "Z"));
    BLOOMTEST_CHECK((*report)["seed"] == 0);
    BLOOMTEST_CHECK((*report)["summary"]["selected"] == 4);
    BLOOMTEST_CHECK((*report)["summary"]["passed"] == 1);
    BLOOMTEST_CHECK((*report)["summary"]["failed"] == 1);
    BLOOMTEST_CHECK((*report)["summary"]["errored"] == 1);
    BLOOMTEST_CHECK((*report)["summary"]["skipped"] == 1);
    BLOOMTEST_CHECK((*report)["summary"]["stopped_early"] == false);
    BLOOMTEST_CHECK((*report)["summary"]["stop_reason"] == "");
    BLOOMTEST_CHECK((*report)["tests"].size() == 4);
    const json::Value& fails = test_named(*report, "json/fails");
    BLOOMTEST_CHECK(fails["status"] == "failed");
    BLOOMTEST_CHECK(fails["suite"] == "json");
    BLOOMTEST_CHECK(fails["name"] == "fails");
    BLOOMTEST_CHECK(text::ends_with(fails["file"].as_string(), "selftest.hpp"));
    BLOOMTEST_CHECK(fails["line"].as_int() > 0);
    BLOOMTEST_CHECK(fails["assertions"] == 1);
    BLOOMTEST_CHECK(fails["records"].size() == 1);
    const json::Value& record = fails["records"][0];
    BLOOMTEST_CHECK(record["outcome"] == "failed");
    BLOOMTEST_CHECK(record["macro"] == "BLOOMTEST_CHECK");
    BLOOMTEST_CHECK(record["expression"] == "1 == 2");
    BLOOMTEST_CHECK(record["expansion"] == "1 == 2");
    BLOOMTEST_CHECK(record["context"] == "why");
    BLOOMTEST_CHECK(record["where"]["line"].as_int() > 0);
    BLOOMTEST_CHECK(text::ends_with(record["where"]["file"].as_string(), "runner_tests.cpp"));
    BLOOMTEST_CHECK(record["where"]["function"].is_string());
    BLOOMTEST_CHECK(test_named(*report, "json/skips")["status"] == "skipped");
    BLOOMTEST_CHECK(test_named(*report, "json/needs")["status"] == "errored");
    BLOOMTEST_CHECK(test_named(*report, "json/needs")["records"][0]["outcome"] == "unmet");
    BLOOMTEST_CHECK(test_named(*report, "json/passes")["status"] == "passed");
    BLOOMTEST_CHECK(test_named(*report, "json/passes")["records"].empty());
}

BLOOMTEST("runner", "the junit reporter describes the run") {
    selftest::Scratch scratch;
    scratch.add("unit", "errors", [] { unmet("missing"); });
    scratch.add("unit", "fails", [] { BLOOMTEST_CHECK(2 < 1); });
    scratch.add("unit", "passes", [] {});
    scratch.add("unit", "skips", [] { skip("later"); });
    const selftest::Ran ran = selftest::run_scratch(scratch, [](RunOptions&) {});
    BLOOMTEST_CHECK(text::starts_with(ran.junit, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuites "));
    BLOOMTEST_CHECK(text::contains(ran.junit, " tests=\"4\" failures=\"1\" errors=\"1\" skipped=\"1\" time=\""));
    BLOOMTEST_CHECK(text::contains(ran.junit, "classname=\"unit\" name=\"fails\""));
    BLOOMTEST_CHECK(text::contains(ran.junit, "<failure message=\""));
    BLOOMTEST_CHECK(text::contains(ran.junit, "runner_tests.cpp:"));
    BLOOMTEST_CHECK(text::contains(ran.junit, "BLOOMTEST_CHECK(2 &lt; 1)"));
    BLOOMTEST_CHECK(text::contains(ran.junit, "<error message="));
    BLOOMTEST_CHECK(text::contains(ran.junit, "<skipped message=\"later\"/>"));
    BLOOMTEST_CHECK(text::contains(ran.junit, "name=\"passes\" file=\""));
    BLOOMTEST_CHECK(ran.junit.ends_with("</testsuites>\n"));
}

BLOOMTEST("runner", "a reporter can write to a file, and a bad path is a usage error") {
    selftest::Scratch scratch;
    passing(scratch, {{"file", "test"}});
    const fs::Path out = tmp_dir() / "report.json";
    RunOptions to_file;
    to_file.reporters = {ReporterSpec{Format::Json, out.string()}};
    const RunResult written = run(to_file, scratch.registry);
    BLOOMTEST_CHECK(written.exit_code == exit_code::success);
    BLOOMTEST_CHECK(parse_json(fs::read(out)).has_value());
    const fs::Path bad = tmp_dir() / "no-such-dir" / "report.txt";
    RunOptions to_nowhere;
    to_nowhere.reporters = {ReporterSpec{Format::Console, bad.string()}};
    const RunResult failed = run(to_nowhere, scratch.registry);
    BLOOMTEST_CHECK(failed.exit_code == exit_code::usage);
    BLOOMTEST_CHECK_FALSE(fs::exists(bad));
}

BLOOMTEST("runner", "given reporters take the place of the configured ones") {
    selftest::Scratch scratch;
    passing(scratch, {{"own", "test"}});
    std::ostringstream mine;
    std::vector<std::unique_ptr<Reporter>> reporters;
    reporters.push_back(make_reporter(Format::Console, mine, ReporterOptions{}));
    std::ostringstream ignored;
    RunOptions options;
    options.sink = &ignored;
    const RunResult result = run(options, scratch.registry, reporters);
    BLOOMTEST_CHECK(result.exit_code == exit_code::success);
    BLOOMTEST_CHECK(text::contains(mine.str(), "1 test: 1 passed"));
    BLOOMTEST_CHECK(ignored.str().empty());
}

BLOOMTEST("runner", "parameter identities are canonical, indexed or explicitly named") {
    const std::vector<int> primitives{4, 9};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(primitives) ==
                    std::vector<std::string>{"[4]", "[9]"});
    const std::vector<bool> booleans{false, true};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(booleans) ==
                    std::vector<std::string>{"[false]", "[true]"});
    const std::vector<float> decimals{0.5F, 1.25F};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(decimals) ==
                    std::vector<std::string>{"[0.5]", "[1.25]"});
    const std::vector<parameter_identity_tests::Mode> modes{
        parameter_identity_tests::Mode::disabled, parameter_identity_tests::Mode::enabled};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(modes) ==
                    std::vector<std::string>{"[2]", "[7]"});
    const std::vector<const char*> text{"open", "closed"};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(text) ==
                    std::vector<std::string>{"[\"open\"]", "[\"closed\"]"});
    const std::vector<parameter_identity_tests::Complex> complex{{4}, {9}};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(complex) ==
                    std::vector<std::string>{"[0]", "[1]"});
    const std::vector<parameter_identity_tests::Named> named{{"open"}, {"closed"}};
    BLOOMTEST_CHECK(bloom::test::detail::parameter_labels(named) ==
                    std::vector<std::string>{"[open]", "[closed]"});
    const std::vector<parameter_identity_tests::Named> duplicates{{"same"}, {"same"}};
    BLOOMTEST_CHECK_THROWS_AS(bloom::test::detail::parameter_labels(duplicates), std::invalid_argument);
}
