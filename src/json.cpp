#include <bloomtest/support/json.hpp>

#include "utf8.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace bloom::test::json {

namespace {

constexpr int kMaxDepth = 200;

[[noreturn]] void type_error(const Value& value, const char* wanted) {
    const char* have = "null";
    switch (value.type()) {
        case Value::Type::Bool:
            have = "a bool";
            break;
        case Value::Type::Number:
            have = "a number";
            break;
        case Value::Type::String:
            have = "a string";
            break;
        case Value::Type::Array:
            have = "an array";
            break;
        case Value::Type::Object:
            have = "an object";
            break;
        case Value::Type::Null:
            break;
    }
    throw std::domain_error(std::string("json: the value is ") + have + ", not " + wanted);
}

template <class Object>
auto find_member(Object& object, std::string_view key) {
    return std::find_if(object.begin(), object.end(),
                        [key](const auto& member) { return member.first == key; });
}

void append_utf8(std::string& out, std::uint32_t point) {
    if (point < 0x80) {
        out.push_back(static_cast<char>(point));
    } else if (point < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (point >> 6)));
        out.push_back(static_cast<char>(0x80 | (point & 0x3F)));
    } else if (point < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (point >> 12)));
        out.push_back(static_cast<char>(0x80 | ((point >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (point & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (point >> 18)));
        out.push_back(static_cast<char>(0x80 | ((point >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((point >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (point & 0x3F)));
    }
}

bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    Value document() {
        skip_space();
        Value root = value(0);
        skip_space();
        if (position_ != text_.size()) {
            fail("unexpected content after the document");
        }
        return root;
    }

private:
    char peek() const noexcept { return position_ < text_.size() ? text_[position_] : '\0'; }

    [[noreturn]] void fail(const char* what) const { throw ParseError(what, position_); }

    [[noreturn]] void fail_at(const char* what, std::size_t offset) const { throw ParseError(what, offset); }

    static bool is_space(char c) noexcept { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

    void skip_space() noexcept {
        while (position_ < text_.size() && is_space(text_[position_])) {
            ++position_;
        }
    }

    void expect(const char* literal) {
        for (const char* c = literal; *c != '\0'; ++c) {
            if (peek() != *c) {
                fail("invalid literal");
            }
            ++position_;
        }
    }

    Value value(int depth) {
        if (depth > kMaxDepth) {
            fail("nesting is deeper than 200 levels");
        }
        switch (peek()) {
            case '{':
                return object(depth);
            case '[':
                return array(depth);
            case '"':
                return Value(string());
            case 't':
                expect("true");
                return Value(true);
            case 'f':
                expect("false");
                return Value(false);
            case 'n':
                expect("null");
                return Value();
            case '-':
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                return number();
            case '\0':
                fail("unexpected end of input");
            default:
                fail("expected a value");
        }
        throw ParseError("unreachable", position_);
    }

    Value object(int depth) {
        ++position_;
        Value::Object members;
        skip_space();
        if (peek() == '}') {
            ++position_;
            return Value(std::move(members));
        }
        for (;;) {
            if (peek() == '\0') {
                fail("unexpected end of input");
            }
            skip_space();
            if (peek() != '"') {
                fail("expected a string key");
            }
            std::string key = string();
            skip_space();
            if (peek() != ':') {
                fail("expected ':' after the key");
            }
            ++position_;
            skip_space();
            members.emplace_back(std::move(key), value(depth + 1));
            skip_space();
            if (peek() == '\0') {
                fail("unexpected end of input");
            }
            if (peek() == ',') {
                ++position_;
                continue;
            }
            if (peek() == '}') {
                ++position_;
                return Value(std::move(members));
            }
            fail("expected ',' or '}'");
        }
    }

    Value array(int depth) {
        ++position_;
        Value::Array items;
        skip_space();
        if (peek() == ']') {
            ++position_;
            return Value(std::move(items));
        }
        for (;;) {
            if (peek() == '\0') {
                fail("unexpected end of input");
            }
            skip_space();
            items.push_back(value(depth + 1));
            skip_space();
            if (peek() == '\0') {
                fail("unexpected end of input");
            }
            if (peek() == ',') {
                ++position_;
                continue;
            }
            if (peek() == ']') {
                ++position_;
                return Value(std::move(items));
            }
            fail("expected ',' or ']'");
        }
    }

    std::uint32_t hex4(std::size_t escape_start) {
        if (position_ + 4 > text_.size()) {
            fail_at("truncated \\u escape", escape_start);
        }
        std::uint32_t point = 0;
        for (int digit = 0; digit < 4; ++digit) {
            const char c = text_[position_++];
            point <<= 4;
            if (c >= '0' && c <= '9') {
                point |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                point |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                point |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                fail_at("invalid \\u escape", escape_start);
            }
        }
        return point;
    }

    std::string string() {
        ++position_;
        std::string out;
        for (;;) {
            if (position_ >= text_.size()) {
                fail("unterminated string");
            }
            const auto byte = static_cast<unsigned char>(text_[position_]);
            if (byte == '"') {
                ++position_;
                return out;
            }
            if (byte == '\\') {
                ++position_;
                const std::size_t escape_start = position_ - 1;
                if (position_ >= text_.size()) {
                    fail_at("unterminated escape", escape_start);
                }
                const char escape = text_[position_++];
                switch (escape) {
                    case '"':
                    case '\\':
                    case '/':
                        out.push_back(escape);
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u': {
                        std::uint32_t point = hex4(escape_start);
                        if (point >= 0xD800 && point <= 0xDBFF) {

                            if (position_ + 2 > text_.size() || text_[position_] != '\\' ||
                                text_[position_ + 1] != 'u') {
                                fail_at("unpaired high surrogate", escape_start);
                            }
                            position_ += 2;
                            const std::uint32_t low = hex4(position_ - 3);
                            if (low < 0xDC00 || low > 0xDFFF) {
                                fail_at("invalid low surrogate", escape_start);
                            }
                            point = 0x10000 + ((point - 0xD800) << 10) + (low - 0xDC00);
                        } else if (point >= 0xDC00 && point <= 0xDFFF) {
                            fail_at("unpaired low surrogate", escape_start);
                        }
                        append_utf8(out, point);
                        break;
                    }
                    default:
                        fail_at("invalid escape", escape_start);
                }
                continue;
            }
            if (byte < 0x20) {
                fail("control character in a string");
            }
            if (byte < 0x80) {
                out.push_back(static_cast<char>(byte));
                ++position_;
                continue;
            }
            const std::size_t length = detail::utf8_sequence(text_, position_);
            if (length == 0) {
                fail("invalid UTF-8 in a string");
            }
            out.append(text_.substr(position_, length));
            position_ += length;
        }
    }

    Value number() {
        const std::size_t start = position_;
        bool integral = true;
        if (peek() == '-') {
            ++position_;
        }
        if (peek() == '0') {
            ++position_;
        } else if (is_digit(peek())) {
            while (is_digit(peek())) {
                ++position_;
            }
        } else {
            fail("invalid number");
        }
        if (peek() == '.') {
            integral = false;
            ++position_;
            if (!is_digit(peek())) {
                fail("a digit must follow the decimal point");
            }
            while (is_digit(peek())) {
                ++position_;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            integral = false;
            ++position_;
            if (peek() == '+' || peek() == '-') {
                ++position_;
            }
            if (!is_digit(peek())) {
                fail("a digit must follow the exponent sign");
            }
            while (is_digit(peek())) {
                ++position_;
            }
        }
        const std::string text(text_.substr(start, position_ - start));
        if (integral) {
            errno = 0;
            const long long parsed = std::strtoll(text.c_str(), nullptr, 10);
            if (errno == 0) {
                return Value(static_cast<std::int64_t>(parsed));
            }
        }

        errno = 0;
        const double parsed = std::strtod(text.c_str(), nullptr);
        if (errno == ERANGE || !std::isfinite(parsed)) {
            fail("number out of range");
        }
        return Value(parsed);
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

void dump_string(std::string& out, const std::string& text) {
    out.push_back('"');
    for (std::size_t index = 0; index < text.size();) {
        const auto byte = static_cast<unsigned char>(text[index]);
        switch (byte) {
            case '"':
                out.append("\\\"");
                break;
            case '\\':
                out.append("\\\\");
                break;
            case '\b':
                out.append("\\b");
                break;
            case '\f':
                out.append("\\f");
                break;
            case '\n':
                out.append("\\n");
                break;
            case '\r':
                out.append("\\r");
                break;
            case '\t':
                out.append("\\t");
                break;
            default:
                if (byte < 0x20) {
                    out.append("\\u00");
                    detail::append_hex_byte(out, byte);
                } else if (byte < 0x80) {
                    out.push_back(static_cast<char>(byte));
                } else {
                    const std::size_t length = detail::utf8_sequence(text, index);
                    if (length != 0) {
                        out.append(text, index, length);
                        index += length - 1;
                    } else {
                        out.append("\xEF\xBF\xBD");
                    }
                }
                break;
        }
        ++index;
    }
    out.push_back('"');
}

void append_indent(std::string& out, int indent, int depth) {
    out.push_back('\n');
    out.append(static_cast<std::size_t>(indent * depth), ' ');
}

void check_writable(const Value& value) {
    if (value.is_number() && !value.is_integer() && !std::isfinite(value.as_double())) {
        throw std::domain_error("json: a non-finite number cannot be written");
    }
}

}

ParseError::ParseError(std::string message, std::size_t offset)
    : std::runtime_error(std::move(message)), offset_(offset) {}

Value::Value(bool value) noexcept : type_(Type::Bool), bool_(value) {}

Value::Value(int value) noexcept : type_(Type::Number), integer_(value) {}
Value::Value(unsigned value) noexcept : type_(Type::Number), integer_(static_cast<std::int64_t>(value)) {}
Value::Value(long value) noexcept : type_(Type::Number), integer_(static_cast<std::int64_t>(value)) {}
Value::Value(unsigned long value) noexcept : type_(Type::Number), integer_(static_cast<std::int64_t>(value)) {}
Value::Value(long long value) noexcept : type_(Type::Number), integer_(value) {}
Value::Value(unsigned long long value) noexcept
    : type_(Type::Number), integer_(static_cast<std::int64_t>(value)) {}

Value::Value(double value) noexcept : type_(Type::Number), exact_(false), integer_(0), number_(value) {}

Value::Value(std::string value) noexcept : type_(Type::String), string_(std::move(value)) {}

Value::Value(Array value) noexcept : type_(Type::Array), array_(std::move(value)) {}

Value::Value(Object value) noexcept : type_(Type::Object), object_(std::move(value)) {}

Value::Value(std::initializer_list<Member> members) : type_(Type::Object), object_(members) {}

Value Value::parse(std::string_view text) { return Parser(text).document(); }

bool Value::is_integer() const noexcept { return type_ == Type::Number && exact_; }

bool Value::as_bool() const {
    if (type_ != Type::Bool) {
        type_error(*this, "a bool");
    }
    return bool_;
}

std::int64_t Value::as_int() const {
    if (type_ != Type::Number) {
        type_error(*this, "a number");
    }
    if (exact_) {
        return integer_;
    }

    if (!std::isfinite(number_) || number_ < -9223372036854775808.0 || number_ >= 9223372036854775808.0) {
        throw std::domain_error("json: the number " + std::to_string(number_) + " is not an int64");
    }
    return static_cast<std::int64_t>(number_);
}

double Value::as_double() const {
    if (type_ != Type::Number) {
        type_error(*this, "a number");
    }
    return exact_ ? static_cast<double>(integer_) : number_;
}

const std::string& Value::as_string() const {
    if (type_ != Type::String) {
        type_error(*this, "a string");
    }
    return string_;
}

const Value::Array& Value::as_array() const {
    if (type_ != Type::Array) {
        type_error(*this, "an array");
    }
    return array_;
}

const Value::Object& Value::as_object() const {
    if (type_ != Type::Object) {
        type_error(*this, "an object");
    }
    return object_;
}

const Value& Value::null_value() {
    static const Value none;
    return none;
}

const Value& Value::operator[](std::string_view key) const {
    if (type_ == Type::Object) {
        const auto member = find_member(object_, key);
        if (member != object_.end()) {
            return member->second;
        }
    }
    return null_value();
}

const Value& Value::operator[](std::size_t index) const {
    if (type_ == Type::Array && index < array_.size()) {
        return array_[index];
    }
    return null_value();
}

Value& Value::operator[](std::string_view key) {
    if (type_ == Type::Null) {
        type_ = Type::Object;
    }
    if (type_ != Type::Object) {
        type_error(*this, "an object");
    }
    const auto member = find_member(object_, key);
    if (member != object_.end()) {
        return member->second;
    }
    object_.emplace_back(std::string(key), Value());
    return object_.back().second;
}

Value& Value::operator[](std::size_t index) {
    if (type_ != Type::Array || index >= array_.size()) {
        throw std::out_of_range("json: there is no element " + std::to_string(index));
    }
    return array_[index];
}

const Value& Value::at(std::string_view pointer) const {
    if (pointer.empty()) {
        return *this;
    }
    if (pointer.front() != '/') {
        throw std::invalid_argument("json: a pointer starts with '/' or is empty");
    }
    const Value* node = this;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = pointer.find('/', start + 1);
        const std::size_t stop = end == std::string_view::npos ? pointer.size() : end;
        std::string token;
        for (std::size_t index = start + 1; index < stop; ++index) {

            if (pointer[index] == '~' && index + 1 < stop && (pointer[index + 1] == '0' || pointer[index + 1] == '1')) {
                token.push_back(pointer[++index] == '0' ? '~' : '/');
            } else {
                token.push_back(pointer[index]);
            }
        }
        const std::string missing = "json: the pointer " + std::string(pointer) + " names no '" + token + "'";
        if (node->is_array()) {
            const bool numeric = !token.empty() && (token == "0" || token.front() != '0') &&
                                 std::all_of(token.begin(), token.end(), is_digit);
            if (!numeric) {
                throw std::out_of_range(missing);
            }
            const auto index = static_cast<std::size_t>(std::strtoull(token.c_str(), nullptr, 10));
            if (index >= node->size()) {
                throw std::out_of_range(missing);
            }
            node = &(*node)[index];
        } else if (node->is_object()) {
            const auto member = find_member(node->as_object(), token);
            if (member == node->as_object().end()) {
                throw std::out_of_range(missing);
            }
            node = &member->second;
        } else {
            throw std::out_of_range(missing);
        }
        if (end == std::string_view::npos) {
            return *node;
        }
        start = end;
    }
}

void Value::push_back(Value item) {
    if (type_ == Type::Null) {
        type_ = Type::Array;
    }
    if (type_ != Type::Array) {
        type_error(*this, "an array");
    }
    array_.push_back(std::move(item));
}

bool Value::contains(std::string_view key) const {
    return type_ == Type::Object && find_member(object_, key) != object_.end();
}

std::size_t Value::size() const noexcept {
    switch (type_) {
        case Value::Type::Array:
            return array_.size();
        case Value::Type::Object:
            return object_.size();
        case Value::Type::Bool:
        case Value::Type::Number:
        case Value::Type::String:
        case Value::Type::Null:
            return 0;
    }
    return 0;
}

void Value::dump_into(std::string& out, int indent, int depth) const {
    check_writable(*this);
    switch (type_) {
        case Value::Type::Null:
            out.append("null");
            return;
        case Value::Type::Bool:
            out.append(bool_ ? "true" : "false");
            return;
        case Value::Type::Number:
            if (exact_) {
                detail::append_integer(out, integer_);
            } else {
                detail::append_float(out, number_);
            }
            return;
        case Value::Type::String:
            dump_string(out, string_);
            return;
        case Value::Type::Array:
            out.push_back('[');
            for (std::size_t index = 0; index < array_.size(); ++index) {
                if (index != 0) {
                    out.push_back(',');
                }
                if (indent >= 0) {
                    append_indent(out, indent, depth + 1);
                }
                array_[index].dump_into(out, indent, depth + 1);
            }
            if (indent >= 0 && !array_.empty()) {
                append_indent(out, indent, depth);
            }
            out.push_back(']');
            return;
        case Value::Type::Object:
            out.push_back('{');
            for (std::size_t index = 0; index < object_.size(); ++index) {
                if (index != 0) {
                    out.push_back(',');
                }
                if (indent >= 0) {
                    append_indent(out, indent, depth + 1);
                }
                dump_string(out, object_[index].first);
                out.push_back(':');
                if (indent >= 0) {
                    out.push_back(' ');
                }
                object_[index].second.dump_into(out, indent, depth + 1);
            }
            if (indent >= 0 && !object_.empty()) {
                append_indent(out, indent, depth);
            }
            out.push_back('}');
            return;
    }
}

std::string Value::dump(int indent) const {
    std::string out;
    dump_into(out, indent, 0);
    return out;
}

bool Value::operator==(const Value& other) const {
    if (type_ == Type::Number && other.type_ == Type::Number) {
        if (exact_ && other.exact_) {
            return integer_ == other.integer_;
        }
        return as_double() == other.as_double();
    }
    if (type_ != other.type_) {
        return false;
    }
    switch (type_) {
        case Value::Type::Null:
            return true;
        case Value::Type::Bool:
            return bool_ == other.bool_;
        case Value::Type::String:
            return string_ == other.string_;
        case Value::Type::Array:
            return array_ == other.array_;
        case Value::Type::Object:

            if (object_.size() != other.object_.size()) {
                return false;
            }
            for (const Member& member : object_) {
                const auto twin = find_member(other.object_, member.first);
                if (twin == other.object_.end() || twin->second != member.second) {
                    return false;
                }
            }
            return true;
        case Value::Type::Number:
            return false;
    }
    return false;
}

}
