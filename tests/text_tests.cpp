#include "selftest.hpp"

#include <regex>

namespace {

using namespace bloom::test;

struct Case {
    const char* pattern;
    const char* text;
    bool matches;
};

const Case kGlobCases[] = {
    {"", "", true},
    {"", "x", false},
    {"abc", "abc", true},
    {"abc", "abd", false},
    {"abc", "xabc", false},
    {"a*c", "ac", true},
    {"a*c", "abbbc", true},
    {"a*c", "abbd", false},
    {"*end", "the-end", true},
    {"start*", "start-of-it", true},
    {"*middle*", "a-middle-b", true},
    {"a*b*c", "abc", true},
    {"a*b*c", "aXbYc", true},
    {"a*b*c", "aXbY", false},
    {"**", "anything at all", true},
    {"a?c", "abc", true},
    {"a?c", "ac", false},
    {"a?c", "abbc", false},
    {"??", "ab", true},
    {"??", "a", false},
    {"[abc]", "b", true},
    {"[abc]", "d", false},
    {"[a-z]", "m", true},
    {"[a-z]", "M", false},
    {"[!a-z]", "M", true},
    {"[!a-z]", "m", false},
    {"[^a-z]", "M", true},
    {"x[0-9]y", "x7y", true},
    {"x[]]", "x]", true},
    {"x[]]", "x", false},
    {"[", "[", true},
    {"a[b", "a[b", true},
    {"[]", "[]", true},
    {"[]", "]", false},
    {"a\\*b", "a*b", true},
    {"a\\*b", "axb", false},
    {"a\\\\b", "a\\b", true},
    {"suite/*", "suite/name", true},
    {"suite/*", "other/name", false},
    {"*/name", "suite/name", true},
    {"[0-9]*", "7 tests", true},
    {"Case", "case", false},
};

}

BLOOMTEST_P("text", "glob pattern", kGlobCases, const Case& case_) {
    BLOOMTEST_CHECK(text::glob(case_.pattern, case_.text) == case_.matches);
}

BLOOMTEST("text", "contains, starts_with and ends_with") {
    BLOOMTEST_CHECK(text::contains("hello world", "lo w"));
    BLOOMTEST_CHECK(text::contains("hello", "hello"));
    BLOOMTEST_CHECK(text::contains("hello", ""));
    BLOOMTEST_CHECK_FALSE(text::contains("hello", "World"));
    BLOOMTEST_CHECK(text::starts_with("hello", "he"));
    BLOOMTEST_CHECK(text::starts_with("hello", ""));
    BLOOMTEST_CHECK(text::starts_with("hello", "hello"));
    BLOOMTEST_CHECK_FALSE(text::starts_with("hello", "ello"));
    BLOOMTEST_CHECK(text::ends_with("hello", "lo"));
    BLOOMTEST_CHECK(text::ends_with("hello", ""));
    BLOOMTEST_CHECK(text::ends_with("hello", "hello"));
    BLOOMTEST_CHECK_FALSE(text::ends_with("hello", "hell"));
}

BLOOMTEST("text", "trim removes ASCII whitespace from both ends") {
    BLOOMTEST_CHECK(text::trim("  padded\t\n") == "padded");
    BLOOMTEST_CHECK(text::trim("none") == "none");
    BLOOMTEST_CHECK(text::trim(" \t\r\n") == "");
    BLOOMTEST_CHECK(text::trim("") == "");
    BLOOMTEST_CHECK(text::trim("a b") == "a b");
}

BLOOMTEST("text", "split keeps the empty fields") {
    BLOOMTEST_CHECK(text::split("a,b,", ',') == std::vector<std::string>{"a", "b", ""});
    BLOOMTEST_CHECK(text::split(",a,,b", ',') == std::vector<std::string>{"", "a", "", "b"});
    BLOOMTEST_CHECK(text::split("", ',') == std::vector<std::string>{""});
    BLOOMTEST_CHECK(text::split("no separator", ',') == std::vector<std::string>{"no separator"});
    BLOOMTEST_CHECK(text::split("a::b::", "::") == std::vector<std::string>{"a", "b", ""});
    BLOOMTEST_CHECK(text::split("a:b:", "::") == std::vector<std::string>{"a:b:"});
}

BLOOMTEST("text", "split with an empty separator is refused") {
    BLOOMTEST_CHECK_THROWS_AS(text::split("one", ""), std::invalid_argument);
}

BLOOMTEST("text", "lines drop the terminator and a final empty line") {
    BLOOMTEST_CHECK(text::lines("a\nb\n") == std::vector<std::string>{"a", "b"});
    BLOOMTEST_CHECK(text::lines("a\nb") == std::vector<std::string>{"a", "b"});
    BLOOMTEST_CHECK(text::lines("a\r\nb\r\n") == std::vector<std::string>{"a", "b"});
    BLOOMTEST_CHECK(text::lines("\n") == std::vector<std::string>{""});
    BLOOMTEST_CHECK(text::lines("a\n\nb") == std::vector<std::string>{"a", "", "b"});
    BLOOMTEST_CHECK(text::lines("").empty());
}

BLOOMTEST("text", "join, lower, upper and replace_all") {
    BLOOMTEST_CHECK(text::join({"a", "b", "c"}, ", ") == "a, b, c");
    BLOOMTEST_CHECK(text::join({}, ", ").empty());
    BLOOMTEST_CHECK(text::join({"only"}, "-") == "only");
    BLOOMTEST_CHECK(text::lower("MiXeD 123 É") == "mixed 123 É");
    BLOOMTEST_CHECK(text::upper("MiXeD 123 é") == "MIXED 123 é");
    BLOOMTEST_CHECK(text::replace_all("a-b-c", "-", "+") == "a+b+c");
    BLOOMTEST_CHECK(text::replace_all("aaaa", "aa", "b") == "bb");
    BLOOMTEST_CHECK(text::replace_all("abc", "", "x") == "abc");
    BLOOMTEST_CHECK(text::replace_all("abc", "x", "y") == "abc");
    BLOOMTEST_CHECK(text::replace_all("a.b.axb", "a", "") == ".b.xb");
}

BLOOMTEST("text", "regular expressions search and match with flags") {
    const text::Regex word("err(or)? code: (\\d+)");
    BLOOMTEST_CHECK(word.search("error code: 42 found"));
    BLOOMTEST_CHECK_FALSE(word.search("all good"));
    BLOOMTEST_CHECK_FALSE(word.matches("error code: 42 found"));
    BLOOMTEST_CHECK(word.matches("error code: 42"));
    BLOOMTEST_CHECK_THROWS_AS(text::Regex("a("), std::regex_error);
    const text::Regex lower("abc");
    BLOOMTEST_CHECK_FALSE(lower.search("ABC"));
    const text::Regex any_case("abc", static_cast<unsigned>(text::Regex::Flag::icase));
    BLOOMTEST_CHECK(any_case.search("ABC"));
    const text::Regex line("^b$", static_cast<unsigned>(text::Regex::Flag::multiline));
    BLOOMTEST_CHECK(line.search("a\nb\nc"));
    BLOOMTEST_CHECK_FALSE(line.search("a\nxb\nc"));
    const text::Regex dot("a.b");
    BLOOMTEST_CHECK_FALSE(dot.search("a\nb"));
    const text::Regex any("a.b", static_cast<unsigned>(text::Regex::Flag::dotall));
    BLOOMTEST_CHECK(any.search("a\nb"));
    BLOOMTEST_CHECK(any.search("axb"));
    const text::Regex dot_all_flags("a.b", static_cast<unsigned>(text::Regex::Flag::dotall) |
                                                static_cast<unsigned>(text::Regex::Flag::icase));
    BLOOMTEST_CHECK(dot_all_flags.search("A\nB"));
    const text::Regex class_dot("a[.]b", static_cast<unsigned>(text::Regex::Flag::dotall));
    BLOOMTEST_CHECK(class_dot.search("a.b"));
    BLOOMTEST_CHECK_FALSE(class_dot.search("axb"));
    text::Regex moved("x");
    text::Regex target(std::move(moved));
    BLOOMTEST_CHECK(target.search("x"));
}

BLOOMTEST("text", "hex helpers convert both ways") {
    BLOOMTEST_CHECK(text::to_hex("\x0a\xff\x41") == "0aff41");
    BLOOMTEST_CHECK(text::to_hex("\x0a\xff", " ") == "0a ff");
    BLOOMTEST_CHECK(text::to_hex("") == "");
    BLOOMTEST_CHECK(text::from_hex("0aff41") == "\x0a\xff\x41");
    BLOOMTEST_CHECK(text::from_hex("0A FF41") == "\x0a\xff\x41");
    BLOOMTEST_CHECK(text::from_hex("0a ff 41") == "\x0a\xff\x41");
    BLOOMTEST_CHECK(text::from_hex("") == "");
    BLOOMTEST_CHECK_THROWS_AS(text::from_hex("0a f"), std::invalid_argument);
    BLOOMTEST_CHECK_THROWS_AS(text::from_hex("0g"), std::invalid_argument);
    BLOOMTEST_CHECK_THROWS_AS(text::from_hex("zz"), std::invalid_argument);
}
