#include "selftest.hpp"

#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace bloom::test;
using selftest::Captured;

const Assertion& only_failure(const Captured& captured) {
    BLOOMTEST_REQUIRE(captured.result.records.size() == 1);
    return captured.result.records.front();
}

enum class Mode { Off, On };

}

BLOOMTEST("assertions", "a passing check records nothing but its count") {
    const Captured captured = selftest::capture([] { BLOOMTEST_CHECK(1 + 1 == 2); });
    BLOOMTEST_CHECK(captured.escaped.empty());
    BLOOMTEST_CHECK(captured.result.status == Status::Passed);
    BLOOMTEST_CHECK(captured.result.records.empty());
    BLOOMTEST_CHECK(captured.result.assertions == 1);
}

BLOOMTEST("assertions", "a failed check keeps the expression, the operands and the line") {
    int count = 1;
    const Captured captured = selftest::capture([&] {
        const std::uint32_t expected = __LINE__ + 1;
        BLOOMTEST_CHECK(count + 1 == 3);
        BLOOMTEST_CHECK(count == expected - expected + 1);
    });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(captured.escaped.empty());
    BLOOMTEST_CHECK(captured.result.status == Status::Failed);
    BLOOMTEST_CHECK(captured.result.assertions == 2);
    BLOOMTEST_CHECK(record.outcome == Outcome::Failed);
    BLOOMTEST_CHECK(record.macro_name == "BLOOMTEST_CHECK");
    BLOOMTEST_CHECK(record.expression == "count + 1 == 3");
    BLOOMTEST_CHECK(record.expansion == "2 == 3");
    BLOOMTEST_CHECK(record.message.empty());
}

BLOOMTEST("assertions", "the record names the file and line of the assertion") {
    std::uint32_t expected = 0;
    const Captured captured = selftest::capture([&] {
        expected = static_cast<std::uint32_t>(__LINE__) + 1;
        BLOOMTEST_CHECK(false);
    });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(text::ends_with(record.where.file, "assertion_tests.cpp"));
    BLOOMTEST_CHECK(record.where.line == expected);
}

BLOOMTEST("assertions", "a failed require ends the test where it failed") {
    int later = 0;
    const Captured captured = selftest::capture([&] {
        BLOOMTEST_REQUIRE(1 == 2);
        later = 1;
        BLOOMTEST_CHECK(false);
    });
    BLOOMTEST_CHECK(captured.escaped == "aborted");
    BLOOMTEST_CHECK(later == 0);
    BLOOMTEST_CHECK(captured.result.status == Status::Failed);
    BLOOMTEST_CHECK(captured.result.records.size() == 1);
    BLOOMTEST_CHECK(captured.result.records.front().macro_name == "BLOOMTEST_REQUIRE");
}

BLOOMTEST("assertions", "every comparison operator expands") {
    const Captured captured = selftest::capture([] {
        BLOOMTEST_CHECK(1 != 1);
        BLOOMTEST_CHECK(2 < 1);
        BLOOMTEST_CHECK(1 <= 0);
        BLOOMTEST_CHECK(1 > 2);
        BLOOMTEST_CHECK(2 >= 3);
    });
    BLOOMTEST_CHECK(captured.result.records.size() == 5);
    const char* expected[] = {"1 != 1", "2 < 1", "1 <= 0", "1 > 2", "2 >= 3"};
    for (std::size_t index = 0; index < 5; ++index) {
        BLOOMTEST_CHECK(captured.result.records[index].expansion == expected[index]);
    }
}

BLOOMTEST("assertions", "a bare value shows what it evaluated to") {
    const Captured captured = selftest::capture([] {
        const std::vector<int> empty;
        BLOOMTEST_CHECK(empty.empty() && empty.size() == 1);
    });

    BLOOMTEST_CHECK(only_failure(captured).expansion == "true  (part of the expression)");
}

BLOOMTEST("assertions", "check_false passes a false expression and fails a true one") {
    const Captured passed = selftest::capture([] { BLOOMTEST_CHECK_FALSE(1 == 2); });
    BLOOMTEST_CHECK(passed.result.status == Status::Passed);
    const Captured failed = selftest::capture([] { BLOOMTEST_REQUIRE_FALSE(Mode::On == Mode::On); });
    BLOOMTEST_CHECK(failed.escaped == "aborted");
    const Assertion& record = only_failure(failed);
    BLOOMTEST_CHECK(record.macro_name == "BLOOMTEST_REQUIRE_FALSE");
    BLOOMTEST_CHECK(record.expansion == "1 == 1");
}

BLOOMTEST("assertions", "a bitwise sub-expression shows both sides and its value") {
    const unsigned flags = 0x12;
    const Captured captured = selftest::capture([&] { BLOOMTEST_CHECK(flags & 0x4u); });
    BLOOMTEST_CHECK(only_failure(captured).expansion == "18 & 4  ->  0");
}

BLOOMTEST("assertions", "and, or and not keep the meaning of the whole expression") {
    const Captured passed = selftest::capture([] {
        BLOOMTEST_CHECK(1 == 1 && 2 == 2);
        BLOOMTEST_CHECK(1 == 2 || 3 == 3);
        BLOOMTEST_CHECK(!(1 == 2));
        BLOOMTEST_CHECK(((1 == 2) && (2 == 2)) || 4 == 4);
    });
    BLOOMTEST_CHECK(passed.result.status == Status::Passed);
    const Captured failed = selftest::capture([] { BLOOMTEST_CHECK(1 == 1 && 2 == 3); });
    BLOOMTEST_CHECK(only_failure(failed).expansion == "1 == 1  (part of the expression)");
}

BLOOMTEST("assertions", "text compares by content, whatever its type") {
    const Captured captured = selftest::capture([] {
        const std::string text = "alpha";
        const std::string_view view = text;
        BLOOMTEST_CHECK(text == "alpha");
        BLOOMTEST_CHECK(view == text);
        BLOOMTEST_CHECK("alpha" == text.c_str());
        BLOOMTEST_CHECK(text != "alpha");
    });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.expansion == "\"alpha\" != \"alpha\"\nthe strings are equal");
}

BLOOMTEST("assertions", "differing strings name the index where they diverge") {
    const Captured captured = selftest::capture([] {
        const std::string actual = "{\"b\":2,\"a\":1}";
        BLOOMTEST_REQUIRE(actual == "{\"a\":1,\"b\":2}");
    });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.expansion ==
                    "\"{\\\"b\\\":2,\\\"a\\\":1}\" == \"{\\\"a\\\":1,\\\"b\\\":2}\"\n"
                    "strings differ at index 2: left has 'b', right has 'a'");
}

BLOOMTEST("assertions", "a long operand is cut so the assertion line stays readable") {
    const std::string long_text(1000, 'x');
    const Captured captured = selftest::capture([&] { BLOOMTEST_CHECK(long_text == std::string(1000, 'y')); });
    const std::string& expansion = only_failure(captured).expansion;
    BLOOMTEST_CHECK(text::contains(expansion, "more bytes)"));
    BLOOMTEST_CHECK(expansion.size() < 700);
}

BLOOMTEST("assertions", "signed and unsigned compare as the built-in operators do") {
    int negative = -1;
    unsigned one = 1;

    const Captured captured = selftest::capture([&] { BLOOMTEST_CHECK(negative < one); });

    BLOOMTEST_CHECK(only_failure(captured).expansion == "-1 < 1");
}

BLOOMTEST("assertions", "enumerations, pointers and mixed numbers") {
    Mode mode = Mode::On;
    const int value = 0;
    const int* pointer = &value;
    double half = 0.5;
    BLOOMTEST_CHECK(mode == Mode::On);
    BLOOMTEST_CHECK(mode != Mode::Off);
    BLOOMTEST_CHECK(pointer == &value);
    BLOOMTEST_CHECK(pointer != nullptr);
    BLOOMTEST_CHECK(half == 0.5);
    BLOOMTEST_CHECK(1 == 1.0);
    const Captured captured = selftest::capture([&] {
        BLOOMTEST_CHECK(mode == Mode::Off);
        BLOOMTEST_CHECK(half == 0.25);
    });
    BLOOMTEST_CHECK(captured.result.records[0].expansion == "1 == 0");
    BLOOMTEST_CHECK(captured.result.records[1].expansion == "0.5 == 0.25");
}

BLOOMTEST("assertions", "containers expand element by element") {
    const Captured captured = selftest::capture([] {
        std::vector<int> actual{1, 2, 2};
        BLOOMTEST_CHECK(actual == std::vector<int>{1, 2, 3});
    });
    BLOOMTEST_CHECK(only_failure(captured).expansion == "[1, 2, 2] == [1, 2, 3]");
}

BLOOMTEST("assertions", "json values compare through their implicit conversions") {
    const json::Value doc = json::Value::parse(R"({"status": 200, "items": ["a"]})");
    BLOOMTEST_CHECK(doc["status"] == 200);
    BLOOMTEST_CHECK(doc["items"][0] == "a");
    BLOOMTEST_CHECK(doc["missing"].is_null());
    const Captured captured = selftest::capture([&] { BLOOMTEST_CHECK(doc["status"] == 404); });
    BLOOMTEST_CHECK(only_failure(captured).expansion == "200 == 404");
}

BLOOMTEST("assertions", "near passes within the tolerance and names the distance otherwise") {
    BLOOMTEST_CHECK_NEAR(1.0, 1.0 + 1e-9, 1e-6);
    const Captured captured = selftest::capture([] { BLOOMTEST_REQUIRE_NEAR(1.0, 1.25, 0.1); });
    BLOOMTEST_CHECK(captured.escaped == "aborted");
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.macro_name == "BLOOMTEST_REQUIRE_NEAR");
    BLOOMTEST_CHECK(text::starts_with(record.expansion, "|1.0 - 1.25| = 0.250000"));
    BLOOMTEST_CHECK(record.message == "expected 1.0 to be within 0.1 of 1.25");
}

BLOOMTEST("assertions", "contains, excludes and matches report with an excerpt of the text") {
    const std::string output = "first\nsecond line\nthird\n";
    BLOOMTEST_CHECK_CONTAINS(output, "second");
    BLOOMTEST_CHECK_EXCLUDES(output, "fourth");
    BLOOMTEST_CHECK_MATCHES(output, "^first\\nsecond line");
    BLOOMTEST_CHECK_MATCHES(output, "third\\n$");
    BLOOMTEST_REQUIRE_MATCHES(output, "th.rd");
    const Captured missing = selftest::capture([&] { BLOOMTEST_CHECK_CONTAINS(output, "fourth"); });
    const Assertion& record = only_failure(missing);
    BLOOMTEST_CHECK(record.expression == "output contains \"fourth\"");
    BLOOMTEST_CHECK(text::starts_with(record.message, "the text (24 bytes): \"first\\nsecond line\\n"));
    const Captured present = selftest::capture([&] { BLOOMTEST_CHECK_EXCLUDES(output, "second"); });
    BLOOMTEST_CHECK(only_failure(present).expansion == "present in");
    const Captured unmatched = selftest::capture([&] { BLOOMTEST_CHECK_MATCHES(output, "^second$"); });
    BLOOMTEST_CHECK(only_failure(unmatched).expansion == "no match in");
}

BLOOMTEST("assertions", "an invalid regular expression fails the assertion instead of the test") {
    const Captured captured = selftest::capture([] { BLOOMTEST_CHECK_MATCHES("abc", "a("); });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.outcome == Outcome::Failed);
    BLOOMTEST_CHECK(text::starts_with(record.message, "invalid regular expression \"a(\""));
    BLOOMTEST_CHECK(captured.result.status == Status::Failed);
    BLOOMTEST_CHECK(captured.result.count(Outcome::Failed) == 1);
}

struct PlainError {
    const char* what() const noexcept { return "plain"; }
};

int throw_runtime() { throw std::runtime_error("runtime boom"); }
int throw_plain() { throw PlainError{}; }
int throw_text() { throw "a string"; }
int identity(int value, int offset) { return value + offset; }
int no_throw() { return 0; }

BLOOMTEST("assertions", "throws passes when anything is thrown and fails otherwise") {
    BLOOMTEST_CHECK_THROWS(throw_runtime());
    BLOOMTEST_CHECK_THROWS(throw_text());
    BLOOMTEST_CHECK_THROWS(throw_plain());
    BLOOMTEST_CHECK_THROWS(identity(1, 2) + throw_runtime());
    const Captured captured = selftest::capture([] { BLOOMTEST_CHECK_THROWS(no_throw()); });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.expansion == "nothing was thrown");
    BLOOMTEST_CHECK(record.message == "expected an exception");
}

BLOOMTEST("assertions", "throws_as names what was thrown when the type differs") {
    BLOOMTEST_CHECK_THROWS_AS(throw_runtime(), std::exception);
    BLOOMTEST_CHECK_THROWS_AS(throw_plain(), PlainError);
    BLOOMTEST_REQUIRE_THROWS_AS(throw_runtime(), std::runtime_error);
    const Captured captured = selftest::capture([] { BLOOMTEST_CHECK_THROWS_AS(throw_runtime(), std::logic_error); });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.expansion == "threw std::runtime_error: runtime boom");
    BLOOMTEST_CHECK(record.message == "expected an exception of type std::logic_error");
    const Captured nothing = selftest::capture([] { BLOOMTEST_CHECK_THROWS_AS(no_throw(), std::exception); });
    BLOOMTEST_CHECK(only_failure(nothing).expansion == "nothing was thrown");
}

BLOOMTEST("assertions", "throws_with compares what() exactly") {
    BLOOMTEST_CHECK_THROWS_WITH(throw_runtime(), "runtime boom");
    const Captured captured = selftest::capture([] { BLOOMTEST_CHECK_THROWS_WITH(throw_runtime(), "other"); });
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.expansion == "threw std::runtime_error: runtime boom");
    BLOOMTEST_CHECK(record.message == "expected what() equal to \"other\"");
}

BLOOMTEST("assertions", "throws_matches needs both the type and a what() that matches") {
    BLOOMTEST_CHECK_THROWS_MATCHES(throw_runtime(), std::runtime_error, "run.*boom");
    const Captured wrong_type = selftest::capture([] {
        BLOOMTEST_CHECK_THROWS_MATCHES(throw_runtime(), std::logic_error, "boom");
    });
    BLOOMTEST_CHECK(text::contains(only_failure(wrong_type).message, "std::logic_error"));
    const Captured wrong_text = selftest::capture([] {
        BLOOMTEST_CHECK_THROWS_MATCHES(throw_runtime(), std::runtime_error, "^boom$");
    });
    BLOOMTEST_CHECK(only_failure(wrong_text).message ==
                    "expected an exception of type std::runtime_error whose what() matches \"^boom$\"");
}

BLOOMTEST("assertions", "nothrow fails with the exception that escaped") {
    BLOOMTEST_CHECK_NOTHROW(identity(1, 2));
    const Captured captured = selftest::capture([] { BLOOMTEST_REQUIRE_NOTHROW(throw_runtime()); });
    BLOOMTEST_CHECK(captured.escaped == "aborted");
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(record.expansion == "threw std::runtime_error: runtime boom");
    BLOOMTEST_CHECK(record.message == "expected no exception");
}

BLOOMTEST("assertions", "an exception no assertion expected fails the test") {
    const Captured captured = selftest::capture([] {
        BLOOMTEST_CHECK(true);
        throw std::logic_error("surprise");
    });
    BLOOMTEST_CHECK(captured.result.status == Status::Failed);
    BLOOMTEST_CHECK(captured.escaped.empty());
    const Assertion& record = captured.result.records.front();
    BLOOMTEST_CHECK(std::string_view(record.macro_name) == "exception");
    BLOOMTEST_CHECK(record.expansion == "std::logic_error: surprise");
    BLOOMTEST_CHECK(record.message == "the test raised std::logic_error: surprise");
}

BLOOMTEST("assertions", "scoped info is attached to the assertions that fail inside it") {
    const Captured captured = selftest::capture([] {
        const int attempt = 2;
        {
            BLOOMTEST_INFO("attempt " << attempt << " of " << 3);
            BLOOMTEST_CHECK(attempt == 3);
        }
        BLOOMTEST_CHECK(attempt == 2);
        BLOOMTEST_CHECK(attempt == 4);
    });
    BLOOMTEST_CHECK(captured.result.records.size() == 2);
    BLOOMTEST_CHECK(captured.result.records[0].context == "attempt 2 of 3");
    BLOOMTEST_CHECK(captured.result.records[1].context.empty());
}

BLOOMTEST("assertions", "capture names the value it shows") {
    const Captured captured = selftest::capture([] {
        const std::vector<int> values{4, 5};
        BLOOMTEST_CAPTURE(values);
        BLOOMTEST_CHECK(values.empty());
    });
    BLOOMTEST_CHECK(only_failure(captured).context == "values = [4, 5]");
}

BLOOMTEST("assertions", "fail reports its message and ends the test") {
    const Captured captured = selftest::capture([] { BLOOMTEST_FAIL("cannot continue with " << 3 << " items"); });
    BLOOMTEST_CHECK(captured.escaped == "aborted");
    const Assertion& record = only_failure(captured);
    BLOOMTEST_CHECK(std::string_view(record.macro_name) == "BLOOMTEST_FAIL");
    BLOOMTEST_CHECK(record.message == "cannot continue with 3 items");
}

BLOOMTEST("assertions", "succeed ends the test, but never hides an earlier failure") {
    const Captured passed = selftest::capture([] { BLOOMTEST_SUCCEED("nothing left to verify"); });
    BLOOMTEST_CHECK(passed.escaped == "aborted");
    BLOOMTEST_CHECK(passed.result.status == Status::Passed);
    BLOOMTEST_CHECK(passed.result.records.empty());
    const Captured failed = selftest::capture([] {
        BLOOMTEST_CHECK(false);
        BLOOMTEST_SUCCEED("irrelevant");
    });
    BLOOMTEST_CHECK(failed.result.status == Status::Failed);
}

BLOOMTEST("assertions", "skip ends the test as skipped with its reason") {
    const Captured captured = selftest::capture([] {
        BLOOMTEST_CHECK(true);
        skip("no device attached");
        BLOOMTEST_CHECK(false);
    });
    BLOOMTEST_CHECK(captured.result.status == Status::Skipped);
    BLOOMTEST_CHECK(captured.escaped == "skipped: no device attached");
    BLOOMTEST_CHECK(captured.result.records.size() == 1);
    BLOOMTEST_CHECK(captured.result.records.front().outcome == Outcome::Skipped);
    BLOOMTEST_CHECK(captured.result.records.front().message == "no device attached");
    const Captured macro = selftest::capture([] { BLOOMTEST_SKIP("pending fix for build " << 42); });
    BLOOMTEST_CHECK(macro.result.problem == "pending fix for build 42");
}

BLOOMTEST("assertions", "skip_unless only skips while the condition fails") {
    const Captured kept = selftest::capture([] { skip_unless(true, "not taken"); });
    BLOOMTEST_CHECK(kept.result.status == Status::Passed);
    const Captured skipped = selftest::capture([] { skip_unless(false, "taken"); });
    BLOOMTEST_CHECK(skipped.result.status == Status::Skipped);
}

BLOOMTEST("assertions", "unmet ends the test as errored, which fails the run") {
    const Captured captured = selftest::capture([] {
        unmet("no interpreter on PATH");
        BLOOMTEST_CHECK(false);
    });
    BLOOMTEST_CHECK(captured.result.status == Status::Errored);
    BLOOMTEST_CHECK(captured.escaped == "unmet: no interpreter on PATH");
    BLOOMTEST_CHECK(captured.result.records.front().outcome == Outcome::Unmet);
    const Captured macro = selftest::capture([] { BLOOMTEST_UNMET("image " << 7 << " absent"); });
    BLOOMTEST_CHECK(macro.result.status == Status::Errored);
    BLOOMTEST_CHECK(macro.result.problem == "image 7 absent");
    const Captured kept = selftest::capture([] { unmet_unless(true, "fine"); });
    BLOOMTEST_CHECK(kept.result.status == Status::Passed);
}

BLOOMTEST("assertions", "a failed check on another thread reaches the test result") {
    const Captured captured = selftest::capture([] {
        std::thread worker([] { BLOOMTEST_CHECK(1 == 2); });
        worker.join();
    });
    BLOOMTEST_CHECK(captured.result.status == Status::Failed);
    BLOOMTEST_CHECK(only_failure(captured).expansion == "1 == 2");
}
