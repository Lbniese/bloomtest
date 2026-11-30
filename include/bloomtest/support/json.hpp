#pragma once

#include <bloomtest/print.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bloom::test::json {

class ParseError : public std::runtime_error {
public:
    ParseError(std::string message, std::size_t offset);

    std::size_t offset() const noexcept { return offset_; }

private:
    std::size_t offset_;
};

class Value {
public:
    using Array = std::vector<Value>;
    using Member = std::pair<std::string, Value>;

    using Object = std::vector<Member>;

    enum class Type : std::uint8_t { Null, Bool, Number, String, Array, Object };

    Value() noexcept = default;
    Value(std::nullptr_t) noexcept {}
    Value(bool value) noexcept;
    Value(int value) noexcept;
    Value(unsigned value) noexcept;
    Value(long value) noexcept;
    Value(unsigned long value) noexcept;
    Value(long long value) noexcept;
    Value(unsigned long long value) noexcept;
    Value(double value) noexcept;
    Value(std::string value) noexcept;
    Value(std::string_view value) : Value(std::string(value)) {}
    Value(const char* value) : Value(std::string(value)) {}
    Value(Array value) noexcept;
    Value(Object value) noexcept;

    Value(std::initializer_list<Member> members);

    static Value array() noexcept { return Value(Array{}); }
    static Value array(Array items) noexcept { return Value(std::move(items)); }
    static Value object() noexcept { return Value(Object{}); }

    static Value parse(std::string_view text);

    Type type() const noexcept { return type_; }
    bool is_null() const noexcept { return type_ == Type::Null; }
    bool is_bool() const noexcept { return type_ == Type::Bool; }
    bool is_number() const noexcept { return type_ == Type::Number; }
    bool is_string() const noexcept { return type_ == Type::String; }
    bool is_array() const noexcept { return type_ == Type::Array; }
    bool is_object() const noexcept { return type_ == Type::Object; }

    bool is_integer() const noexcept;

    bool as_bool() const;
    std::int64_t as_int() const;
    double as_double() const;
    const std::string& as_string() const;
    const Array& as_array() const;
    const Object& as_object() const;

    const Value& operator[](std::string_view key) const;
    const Value& operator[](std::size_t index) const;

    Value& operator[](std::string_view key);
    Value& operator[](std::size_t index);

    void push_back(Value item);

    const Value& at(std::string_view pointer) const;
    bool contains(std::string_view key) const;

    std::size_t size() const noexcept;
    bool empty() const noexcept { return size() == 0; }

    std::string dump(int indent = -1) const;

    bool operator==(const Value& other) const;
    bool operator!=(const Value& other) const { return !(*this == other); }

private:
    static const Value& null_value();
    void dump_into(std::string& out, int indent, int depth) const;

    Type type_ = Type::Null;
    bool bool_ = false;

    bool exact_ = true;
    std::int64_t integer_ = 0;
    double number_ = 0.0;
    std::string string_;

    Array array_;
    Object object_;
};

}

namespace bloom::test {

template <>
struct Printer<json::Value> {
    static void print(std::string& out, const json::Value& value) { out += value.dump(); }
};

}
