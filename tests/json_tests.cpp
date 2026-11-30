#include "selftest.hpp"

#include <cstdint>
#include <limits>

namespace {

using namespace bloom::test;
using json::Value;

std::size_t offset_of_error(std::string_view text) {
    try {
        Value::parse(text);
    } catch (const json::ParseError& error) {
        return error.offset();
    }
    return std::numeric_limits<std::size_t>::max();
}

}

BLOOMTEST("json", "every kind of value parses and knows its type") {
    const Value doc = Value::parse(R"( {"null": null, "bool": true, "int": -12, "real": 1.5e2, "text": "hi", "array": [1, "two"], "object": {"k": []}} )");
    BLOOMTEST_CHECK(doc.is_object());
    BLOOMTEST_CHECK(doc.size() == 7);
    BLOOMTEST_CHECK(doc["null"].is_null());
    BLOOMTEST_CHECK(doc["bool"].is_bool());
    BLOOMTEST_CHECK(doc["bool"].as_bool());
    BLOOMTEST_CHECK(doc["int"].is_number());
    BLOOMTEST_CHECK(doc["int"].is_integer());
    BLOOMTEST_CHECK(doc["int"].as_int() == -12);
    BLOOMTEST_CHECK(doc["real"].is_number());
    BLOOMTEST_CHECK_FALSE(doc["real"].is_integer());
    BLOOMTEST_CHECK_NEAR(doc["real"].as_double(), 150.0, 1e-9);
    BLOOMTEST_CHECK(doc["text"].as_string() == "hi");
    BLOOMTEST_CHECK(doc["array"].is_array());
    BLOOMTEST_CHECK(doc["array"].size() == 2);
    BLOOMTEST_CHECK(doc["array"][1].as_string() == "two");
    BLOOMTEST_CHECK(doc["object"]["k"].is_array());
    BLOOMTEST_CHECK(doc["object"]["k"].empty());
    BLOOMTEST_CHECK(doc.type() == Value::Type::Object);
}

BLOOMTEST("json", "scalars, arrays and empty containers parse on their own") {
    BLOOMTEST_CHECK(Value::parse("null").is_null());
    BLOOMTEST_CHECK(Value::parse(" false ").as_bool() == false);
    BLOOMTEST_CHECK(Value::parse("[]").is_array());
    BLOOMTEST_CHECK(Value::parse("{}").is_object());
    BLOOMTEST_CHECK(Value::parse("\"\"").as_string().empty());
    BLOOMTEST_CHECK(Value::parse("0").as_int() == 0);
    BLOOMTEST_CHECK(Value::parse("-0").as_int() == 0);
    BLOOMTEST_CHECK(Value::parse("  \t\n\r7\r\n").as_int() == 7);
}

BLOOMTEST("json", "integers keep all 64 bits and larger numbers become doubles") {
    BLOOMTEST_CHECK(Value::parse("9007199254740993").as_int() == 9007199254740993ll);
    BLOOMTEST_CHECK(Value::parse("9223372036854775807").as_int() == std::numeric_limits<std::int64_t>::max());
    BLOOMTEST_CHECK(Value::parse("-9223372036854775808").as_int() == std::numeric_limits<std::int64_t>::min());
    const Value beyond = Value::parse("9223372036854775808");
    BLOOMTEST_CHECK(beyond.is_number());
    BLOOMTEST_CHECK_FALSE(beyond.is_integer());
    BLOOMTEST_CHECK(beyond.as_double() == 9223372036854775808.0);
    BLOOMTEST_CHECK(Value::parse("1.0").as_double() == 1.0);
    BLOOMTEST_CHECK(Value::parse("1.25").as_int() == 1);
    BLOOMTEST_CHECK(Value::parse("2e3").as_int() == 2000);
}

BLOOMTEST("json", "malformed input is rejected where it goes wrong") {
    BLOOMTEST_CHECK(offset_of_error("") == 0);
    BLOOMTEST_CHECK(offset_of_error("{") == 1);
    BLOOMTEST_CHECK(offset_of_error("[1, 2") == 5);
    BLOOMTEST_CHECK(offset_of_error("{\"a\":1") == 6);
    BLOOMTEST_CHECK(offset_of_error("{\"a\":1,}") == 7);
    BLOOMTEST_CHECK(offset_of_error("[1,]") == 3);
    BLOOMTEST_CHECK(offset_of_error("{\"a\" 1}") == 5);
    BLOOMTEST_CHECK(offset_of_error("{a: 1}") == 1);
    BLOOMTEST_CHECK(offset_of_error("1 2") == 2);
    BLOOMTEST_CHECK(offset_of_error("nul") == 3);
    BLOOMTEST_CHECK(offset_of_error("tru") == 3);
    BLOOMTEST_CHECK(offset_of_error("True") == 0);
    BLOOMTEST_CHECK(offset_of_error("01") == 1);
    BLOOMTEST_CHECK(offset_of_error("+1") == 0);
    BLOOMTEST_CHECK(offset_of_error(".5") == 0);
    BLOOMTEST_CHECK(offset_of_error("1.") == 2);
    BLOOMTEST_CHECK(offset_of_error("1e") == 2);
    BLOOMTEST_CHECK(offset_of_error("1e+") == 3);
    BLOOMTEST_CHECK(offset_of_error("-") == 1);
    BLOOMTEST_CHECK(offset_of_error("NaN") == 0);
    BLOOMTEST_CHECK(offset_of_error("Infinity") == 0);
    BLOOMTEST_CHECK(offset_of_error("[]comment") == 2);
    BLOOMTEST_CHECK_THROWS_AS(Value::parse("["), json::ParseError);
}

BLOOMTEST("json", "malformed strings are rejected") {
    BLOOMTEST_CHECK(offset_of_error("\"unterminated") == 13);
    BLOOMTEST_CHECK(offset_of_error("\"bad \\q\"") == 5);
    BLOOMTEST_CHECK(offset_of_error("\"trailing \\") == 10);
    BLOOMTEST_CHECK(offset_of_error("\"\\u12\"") == 1);
    BLOOMTEST_CHECK(offset_of_error("\"\\u12G4\"") == 1);
    std::string control = "\"a";
    control.push_back(static_cast<char>(0x1F));
    control += "b\"";
    BLOOMTEST_CHECK(offset_of_error(control) == 2);
    std::string invalid_utf8 = "\"a";
    invalid_utf8.push_back(static_cast<char>(0xC3));
    invalid_utf8 += "\"";
    BLOOMTEST_CHECK(offset_of_error(invalid_utf8) == 2);
    BLOOMTEST_CHECK(offset_of_error("\"\\uD800\"") == 1);
    BLOOMTEST_CHECK(offset_of_error("\"\\uDC00\"") == 1);
    BLOOMTEST_CHECK(offset_of_error("\"\\uD800\\u0041\"") == 1);
}

BLOOMTEST("json", "escapes decode, including surrogate pairs and UTF-8 text") {
    BLOOMTEST_CHECK(Value::parse(R"("\"\\\/\b\f\n\r\t")").as_string() == "\"\\/\b\f\n\r\t");
    BLOOMTEST_CHECK(Value::parse(R"("\u0041")").as_string() == "A");
    BLOOMTEST_CHECK(Value::parse(R"("\u00e9")").as_string() == "\xc3\xa9");
    BLOOMTEST_CHECK(Value::parse(R"("\u4e2d")").as_string() == "\xe4\xb8\xad");
    BLOOMTEST_CHECK(Value::parse(R"("\uD83D\uDE00")").as_string() == "\xF0\x9F\x98\x80");
    BLOOMTEST_CHECK(Value::parse("\"é中\"").as_string() == "é中");
}

BLOOMTEST("json", "nesting is bounded") {
    std::string deep(400, '[');
    deep += std::string(400, ']');
    BLOOMTEST_CHECK(offset_of_error(deep) == 201);
    std::string fine(200, '[');
    fine += std::string(200, ']');
    BLOOMTEST_CHECK(Value::parse(fine).is_array());
}

BLOOMTEST("json", "the error names the problem and its offset") {
    try {
        Value::parse("[1, 2");
        BLOOMTEST_FAIL("the malformed document was accepted");
    } catch (const json::ParseError& error) {
        BLOOMTEST_CHECK(error.offset() == 5);
        BLOOMTEST_CHECK(std::string_view(error.what()) == "unexpected end of input");
    }
}

BLOOMTEST("json", "indexing an absent member or index reads as null") {
    const Value doc = Value::parse(R"({"a": {"b": [10, 20]}, "n": null})");
    BLOOMTEST_CHECK(doc["a"]["b"][1].as_int() == 20);
    BLOOMTEST_CHECK(doc["missing"]["deeper"][3].is_null());
    BLOOMTEST_CHECK(doc["a"]["b"][2].is_null());
    BLOOMTEST_CHECK(doc["a"]["b"]["0"].is_null());
    BLOOMTEST_CHECK(doc["n"]["anything"].is_null());
    BLOOMTEST_CHECK(doc[999].is_null());
    BLOOMTEST_CHECK(doc.contains("a"));
    BLOOMTEST_CHECK_FALSE(doc.contains("missing"));
    BLOOMTEST_CHECK_FALSE(doc["a"].contains("c"));
}

BLOOMTEST("json", "readers refuse a value of another type") {
    const Value doc = Value::parse(R"({"a": 1, "b": [2], "c": "x"})");
    BLOOMTEST_CHECK_THROWS_AS(doc["a"].as_string(), std::domain_error);
    BLOOMTEST_CHECK_THROWS_AS(doc["b"].as_int(), std::domain_error);
    BLOOMTEST_CHECK_THROWS_AS(doc["c"].as_array(), std::domain_error);
    BLOOMTEST_CHECK_THROWS_AS(doc.as_bool(), std::domain_error);
    BLOOMTEST_CHECK_THROWS_AS(doc["missing"].as_double(), std::domain_error);
    BLOOMTEST_CHECK(Value::parse("1.5").as_int() == 1);
    BLOOMTEST_CHECK(Value::parse("-1.5").as_int() == -1);
    BLOOMTEST_CHECK_THROWS_AS(Value::parse("1e30").as_int(), std::domain_error);
}

BLOOMTEST("json", "pointers resolve through objects and arrays") {
    const Value doc = Value::parse(R"({"items": [{"name": "probe"}], "a/b": 1, "m~n": 2})");
    BLOOMTEST_CHECK(doc.at("/items/0/name").as_string() == "probe");
    BLOOMTEST_CHECK(doc.at("/items").size() == 1);
    BLOOMTEST_CHECK(doc.at("").is_object());
    BLOOMTEST_CHECK(doc.at("/a~1b").as_int() == 1);
    BLOOMTEST_CHECK(doc.at("/m~0n").as_int() == 2);
    BLOOMTEST_CHECK_THROWS_AS(doc.at("/items/1"), std::out_of_range);
    BLOOMTEST_CHECK_THROWS_AS(doc.at("/items/x"), std::out_of_range);
    BLOOMTEST_CHECK_THROWS_AS(doc.at("/missing"), std::out_of_range);
    BLOOMTEST_CHECK_THROWS_AS(doc.at("/items/0/name/deeper"), std::out_of_range);
    BLOOMTEST_CHECK_THROWS_AS(doc.at("items"), std::invalid_argument);
}

BLOOMTEST("json", "values are built from scalars, arrays and object literals") {
    const Value doc = Value{{"name", "probe"}, {"retries", 3}, {"ratio", 0.5}, {"on", true}, {"none", nullptr}};
    BLOOMTEST_CHECK(doc["name"] == "probe");
    BLOOMTEST_CHECK(doc["retries"] == 3);
    BLOOMTEST_CHECK(doc["ratio"] == 0.5);
    BLOOMTEST_CHECK(doc["on"] == true);
    BLOOMTEST_CHECK(doc["none"].is_null());
    const Value defaults;
    BLOOMTEST_CHECK(defaults.is_null());
    Value array = Value::array();
    array.push_back(1);
    array.push_back("two");
    BLOOMTEST_CHECK(array.size() == 2);
    BLOOMTEST_CHECK(array[1] == "two");
    Value from_null;
    from_null.push_back(Value());
    BLOOMTEST_CHECK(from_null.is_array());
    Value grown;
    grown["a"]["b"] = 5;
    BLOOMTEST_CHECK(grown.at("/a/b") == 5);
    grown["a"] = Value{{"c", 1}};
    BLOOMTEST_CHECK(grown["a"]["c"] == 1);
    BLOOMTEST_CHECK_THROWS_AS(grown["a"][0] = 1, std::out_of_range);
    const Value large = 4294967296ull;
    BLOOMTEST_CHECK(large.as_int() == 4294967296ll);
}

BLOOMTEST("json", "dumping produces compact and indented JSON that parses back") {
    const Value doc = Value{{"b", Value::array({1, 2})}, {"a", "x\n"}};
    BLOOMTEST_CHECK(doc.dump() == R"({"b":[1,2],"a":"x\n"})");
    BLOOMTEST_CHECK(doc.dump(2) == "{\n  \"b\": [\n    1,\n    2\n  ],\n  \"a\": \"x\\n\"\n}");
    BLOOMTEST_CHECK(Value::parse(doc.dump()) == doc);
    BLOOMTEST_CHECK(Value::parse(doc.dump(2)) == doc);
    BLOOMTEST_CHECK(Value::parse("[]").dump() == "[]");
    BLOOMTEST_CHECK(Value::parse("{}").dump() == "{}");
    BLOOMTEST_CHECK(Value(true).dump() == "true");
    BLOOMTEST_CHECK(Value(12).dump() == "12");
    BLOOMTEST_CHECK(Value(0.25).dump() == "0.25");
    BLOOMTEST_CHECK(Value(1e100).dump() == "1e+100");
    BLOOMTEST_CHECK(Value(std::string("a\"b\\c\t")).dump() == R"("a\"b\\c\t")");
    std::string control = "a";
    control.push_back(static_cast<char>(0x0B));
    BLOOMTEST_CHECK(Value(control).dump() == "\"a\\u000b\"");
    std::string broken = "a";
    broken.push_back(static_cast<char>(0xFF));
    BLOOMTEST_CHECK(Value(broken).dump() == "\"a\xEF\xBF\xBD\"");
    BLOOMTEST_CHECK_THROWS_AS(Value(1.0 / 0.0).dump(), std::domain_error);
    const Value nested = Value{{"x", Value::array({Value(0.0 / 0.0)})}};
    BLOOMTEST_CHECK_THROWS_AS(nested.dump(), std::domain_error);
}

BLOOMTEST("json", "equality ignores object order and compares numbers by value") {
    const Value left = Value::parse(R"({"a": 1, "b": [1, 2]})");
    const Value right = Value::parse("{\n  \"b\": [1.0, 2.0],\n  \"a\": 1.0\n}");
    BLOOMTEST_CHECK(left == right);
    BLOOMTEST_CHECK(left == Value{{"a", 1}, {"b", Value::array({1, 2})}});
    BLOOMTEST_CHECK(left != Value{{"a", 1}});
    BLOOMTEST_CHECK(left != Value{{"a", 1}, {"b", Value::array({1, 2})}, {"c", 3}});
    BLOOMTEST_CHECK(left != Value{{"a", 1}, {"b", Value::array({2, 1})}});
    BLOOMTEST_CHECK(left != Value{{"a", 1}, {"B", Value::array({1, 2})}});
    BLOOMTEST_CHECK(Value(1) == Value(1.0));
    BLOOMTEST_CHECK(Value(1) != Value("1"));
    BLOOMTEST_CHECK(Value() == Value(nullptr));
    BLOOMTEST_CHECK(Value() != Value(0));
    BLOOMTEST_CHECK(Value::array({1}) != Value{{"0", 1}});
}

BLOOMTEST("json", "a value prints as compact JSON inside an assertion") {
    const Value doc = Value::parse(R"({"ok": false})");
    const auto captured = selftest::capture([&] { BLOOMTEST_CHECK(doc == Value{{"ok", true}}); });
    BLOOMTEST_CHECK(captured.result.records.front().expansion == R"({"ok":false} == {"ok":true})");
    std::string out;
    print(out, Value(7));
    BLOOMTEST_CHECK(out == "7");
}

BLOOMTEST("json", "members keep their order and a repeated key resolves to the first") {
    const Value doc = Value::parse(R"({"z": 1, "a": 2, "z": 3})");
    BLOOMTEST_CHECK(doc.as_object()[0].first == "z");
    BLOOMTEST_CHECK(doc.as_object()[1].first == "a");
    BLOOMTEST_CHECK(doc.size() == 3);
    BLOOMTEST_CHECK(doc["z"] == 1);
    BLOOMTEST_CHECK(doc.dump() == R"({"z":1,"a":2,"z":3})");
}
