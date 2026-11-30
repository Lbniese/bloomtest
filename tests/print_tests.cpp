#include "selftest.hpp"

#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <variant>

namespace {

struct Opaque {
    int secret = 7;
};

struct Streamable {};
std::ostream& operator<<(std::ostream& stream, const Streamable&) { return stream << "streamable"; }

struct Point {
    int x;
    int y;
};

enum class Mode { Off, On };
enum Legacy { kFirst = 3, kSecond = 9 };

}

template <>
struct bloom::test::Printer<Point> {
    static void print(std::string& out, const Point& point) {
        out += "(" + std::to_string(point.x) + ", " + std::to_string(point.y) + ")";
    }
};

namespace {

using namespace bloom::test;

}

BLOOMTEST("print", "numbers, booleans and characters") {
    BLOOMTEST_CHECK(to_string(42) == "42");
    BLOOMTEST_CHECK(to_string(-7) == "-7");
    BLOOMTEST_CHECK(to_string(42u) == "42");
    BLOOMTEST_CHECK(to_string(1ll << 40) == "1099511627776");
    BLOOMTEST_CHECK(to_string(static_cast<unsigned char>(200)) == "200");
    BLOOMTEST_CHECK(to_string(static_cast<signed char>(-3)) == "-3");
    BLOOMTEST_CHECK(to_string(true) == "true");
    BLOOMTEST_CHECK(to_string(false) == "false");
    BLOOMTEST_CHECK(to_string('a') == "'a'");
    BLOOMTEST_CHECK(to_string('\n') == "'\\n'");
    BLOOMTEST_CHECK(to_string(std::byte{0x2A}) == "0x2a");
}

BLOOMTEST("print", "floating point values round-trip") {
    BLOOMTEST_CHECK(to_string(0.1) == "0.1");
    BLOOMTEST_CHECK(to_string(1.0 / 3.0) == "0.3333333333333333");
    BLOOMTEST_CHECK(to_string(1e20) == "1e+20");
    BLOOMTEST_CHECK(to_string(100000.0) == "100000");
    BLOOMTEST_CHECK(to_string(1.0 / 0.0) == "inf");
    BLOOMTEST_CHECK(to_string(-1.0 / 0.0) == "-inf");
    BLOOMTEST_CHECK(to_string(3.5f) == "3.5");
    const std::string quiet = to_string(0.0 / 0.0);
    BLOOMTEST_CHECK(quiet == "nan" || quiet == "-nan");
    BLOOMTEST_CHECK(to_string(2.0) == std::string("2"));
}

BLOOMTEST("print", "text is quoted and escaped") {
    BLOOMTEST_CHECK(to_string(std::string("hi")) == "\"hi\"");
    BLOOMTEST_CHECK(to_string(std::string_view("v")) == "\"v\"");
    BLOOMTEST_CHECK(to_string("literal") == "\"literal\"");
    BLOOMTEST_CHECK(to_string(std::string("a\"b\\c")) == "\"a\\\"b\\\\c\"");
    BLOOMTEST_CHECK(to_string(std::string("tab\there\nnew\r")) == "\"tab\\there\\nnew\\r\"");
    const char* missing = nullptr;
    BLOOMTEST_CHECK(to_string(missing) == "nullptr");
    BLOOMTEST_CHECK(to_string(nullptr) == "nullptr");
}

BLOOMTEST("print", "unprintable bytes become escapes and valid UTF-8 stays readable") {
    std::string text = "a";
    text.push_back(static_cast<char>(0x01));
    text.push_back(static_cast<char>(0x7F));
    text.push_back(static_cast<char>(0xFF));
    text += "é中";
    BLOOMTEST_CHECK(to_string(text) == "\"a\\x01\\x7f\\xffé中\"");
}

BLOOMTEST("print", "pointers show an address and enumerations their value") {
    const int value = 0;
    BLOOMTEST_CHECK(text::starts_with(to_string(&value), "0x"));
    BLOOMTEST_CHECK(to_string(Mode::On) == "1");
    BLOOMTEST_CHECK(to_string(kSecond) == "9");
}

BLOOMTEST("print", "containers show their elements") {
    BLOOMTEST_CHECK(to_string(std::vector<int>{1, 2, 3}) == "[1, 2, 3]");
    BLOOMTEST_CHECK(to_string(std::vector<int>{}) == "[]");
    BLOOMTEST_CHECK(to_string(std::vector<std::string>{"a", "b"}) == "[\"a\", \"b\"]");
    BLOOMTEST_CHECK(to_string(std::vector<bool>{true, false}) == "[true, false]");
    BLOOMTEST_CHECK(to_string(std::vector<std::vector<int>>{{1}, {}}) == "[[1], []]");
    const int array[] = {4, 5};
    BLOOMTEST_CHECK(to_string(array) == "[4, 5]");
    BLOOMTEST_CHECK(to_string(std::map<std::string, int>{{"b", 2}, {"a", 1}}) == "{\"a\": 1, \"b\": 2}");
    BLOOMTEST_CHECK(to_string(std::map<int, std::vector<int>>{{1, {1, 2}}}) == "{1: [1, 2]}");
    BLOOMTEST_CHECK(to_string(std::pair<int, std::string>(1, "x")) == "(1, \"x\")");
    BLOOMTEST_CHECK(to_string(std::tuple<int, double, char>(1, 0.5, 'c')) == "(1, 0.5, 'c')");
    BLOOMTEST_CHECK(to_string(std::make_tuple()) == "()");
}

BLOOMTEST("print", "optional, variant and smart pointers") {
    BLOOMTEST_CHECK(to_string(std::optional<int>{}) == "none");
    BLOOMTEST_CHECK(to_string(std::optional<int>{5}) == "some(5)");
    BLOOMTEST_CHECK(to_string(std::optional<std::string>{"x"}) == "some(\"x\")");
    BLOOMTEST_CHECK(to_string(std::variant<int, std::string>("x")) == "<\"x\">");
    BLOOMTEST_CHECK(to_string(std::variant<int, std::string>(3)) == "<3>");
    BLOOMTEST_CHECK(to_string(std::unique_ptr<int>{}) == "null");
    BLOOMTEST_CHECK(to_string(std::make_unique<int>(9)) == "9");
    BLOOMTEST_CHECK(to_string(std::make_shared<std::string>("s")) == "\"s\"");
    BLOOMTEST_CHECK(to_string(std::weak_ptr<int>{}) == "expired");
}

BLOOMTEST("print", "exceptions, paths, error codes and streams") {
    BLOOMTEST_CHECK(to_string(std::runtime_error("boom")) == "std::runtime_error: boom");
    BLOOMTEST_CHECK(to_string(std::filesystem::path("/tmp/x")) == "\"/tmp/x\"");
    const std::string missing_file = to_string(std::make_error_code(std::errc::no_such_file_or_directory));
    BLOOMTEST_CHECK(missing_file == "No such file or directory (generic:2)");
    BLOOMTEST_CHECK(to_string(std::error_code{}) == "no error");
    BLOOMTEST_CHECK(to_string(Streamable{}) == "streamable");
}

BLOOMTEST("print", "anything else shows its type, or its bytes on request") {

    BLOOMTEST_CHECK(text::starts_with(to_string(Opaque{}), "{"));
    BLOOMTEST_CHECK(text::ends_with(to_string(Opaque{}), "Opaque}"));
    const std::string address = to_string(Opaque{});
    const std::string raw = to_string(bytes(Opaque{}));
    BLOOMTEST_CHECK(text::contains(raw, "07"));
    BLOOMTEST_CHECK(to_string(Point{2, 3}) == "(2, 3)");
}

BLOOMTEST("print", "hex renders byte ranges") {
    BLOOMTEST_CHECK(to_string(hex(std::vector<std::uint8_t>{0x0a, 0xff})) == "0aff");
    BLOOMTEST_CHECK(to_string(hex(std::vector<std::uint8_t>{0x0a, 0xff}, " ")) == "0a ff");
    const std::string bytes_text = "\x01\x02\x41";
    BLOOMTEST_CHECK(to_string(hex(bytes_text)) == "010241");
    const std::vector<std::byte> coded{std::byte{0x01}, std::byte{0x2c}};
    BLOOMTEST_CHECK(to_string(hex(coded)) == "012c");
}

BLOOMTEST("print", "messages show text as itself and values in operand form") {
    const std::string text = (detail::MessageStream() << "n=" << 3 << " v=" << std::vector<int>{1}
                                                     << " s=" << std::string("ab") << " end")
                                 .take();
    BLOOMTEST_CHECK(text == "n=3 v=[1] s=ab end");
    const std::string char_text = (detail::MessageStream() << 'a' << 'b').take();
    BLOOMTEST_CHECK(char_text == "ab");
    const std::string escaped_text = (detail::MessageStream() << escaped("a\nb")).take();
    BLOOMTEST_CHECK(escaped_text == "\"a\\nb\"");
    std::string direct;
    write(direct, "count=");
    write(direct, 2);
    BLOOMTEST_CHECK(direct == "count=2");
    const char* missing = nullptr;
    const std::string null_text = (detail::MessageStream() << missing).take();
    BLOOMTEST_CHECK(null_text == "nullptr");
}
