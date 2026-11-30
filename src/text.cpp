#include <bloomtest/print.hpp>
#include <bloomtest/support/text.hpp>

#include <cctype>
#include <regex>
#include <stdexcept>

namespace bloom::test::text {

bool contains(std::string_view text, std::string_view part) noexcept {
    return text.find(part) != std::string_view::npos;
}

bool starts_with(std::string_view text, std::string_view prefix) noexcept {
    return text.substr(0, prefix.size()) == prefix;
}

bool ends_with(std::string_view text, std::string_view suffix) noexcept {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t next = text.find(separator, start);
        if (next == std::string_view::npos) {
            fields.emplace_back(text.substr(start));
            return fields;
        }
        fields.emplace_back(text.substr(start, next - start));
        start = next + 1;
    }
}

std::vector<std::string> split(std::string_view text, std::string_view separator) {
    if (separator.empty()) {
        throw std::invalid_argument("split: the separator is empty");
    }
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t next = text.find(separator, start);
        if (next == std::string_view::npos) {
            fields.emplace_back(text.substr(start));
            return fields;
        }
        fields.emplace_back(text.substr(start, next - start));
        start = next + separator.size();
    }
}

std::vector<std::string> lines(std::string_view text) {
    std::vector<std::string> result;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        result.emplace_back(line);
        start = end + 1;
    }
    return result;
}

std::string join(const std::vector<std::string>& parts, std::string_view separator) {
    std::string out;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        if (index != 0) {
            out += separator;
        }
        out += parts[index];
    }
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string replace_all(std::string_view text, std::string_view from, std::string_view to) {
    if (from.empty()) {
        return std::string(text);
    }
    std::string out;
    std::size_t start = 0;
    for (;;) {
        const std::size_t next = text.find(from, start);
        if (next == std::string_view::npos) {
            out.append(text.substr(start));
            return out;
        }
        out.append(text.substr(start, next - start));
        out.append(to);
        start = next + from.size();
    }
}

namespace {

bool glob_match(const char* pattern, const char* pattern_end, const char* text, const char* text_end) noexcept {
    while (pattern < pattern_end) {
        const char c = *pattern;
        if (c == '*') {
            while (pattern < pattern_end && *pattern == '*') {
                ++pattern;
            }
            if (pattern == pattern_end) {
                return true;
            }
            for (const char* rest = text; rest <= text_end; ++rest) {
                if (glob_match(pattern, pattern_end, rest, text_end)) {
                    return true;
                }
            }
            return false;
        }
        if (text == text_end) {
            return false;
        }
        if (c == '?') {
            ++pattern;
            ++text;
            continue;
        }
        if (c == '[') {
            const char* close = pattern + 1;
            if (close < pattern_end && (*close == '!' || *close == '^')) {
                ++close;
            }
            if (close < pattern_end && *close == ']') {
                ++close;
            }
            while (close < pattern_end && *close != ']') {
                ++close;
            }
            if (close == pattern_end) {

                if (*text != '[') {
                    return false;
                }
                ++pattern;
                ++text;
                continue;
            }
            const char* item = pattern + 1;
            bool negated = false;
            if (*item == '!' || *item == '^') {
                negated = true;
                ++item;
            }
            bool matched = false;
            for (; item < close; ++item) {
                if (item + 2 < close && item[1] == '-') {
                    if (item[0] <= *text && *text <= item[2]) {
                        matched = true;
                    }
                    item += 2;
                } else if (*item == *text) {
                    matched = true;
                }
            }
            if (matched == negated) {
                return false;
            }
            pattern = close + 1;
            ++text;
            continue;
        }
        if (c == '\\' && pattern + 1 < pattern_end) {
            ++pattern;
        }
        if (*pattern != *text) {
            return false;
        }
        ++pattern;
        ++text;
    }
    return text == text_end;
}

}

bool glob(std::string_view pattern, std::string_view text) noexcept {    return glob_match(pattern.data(), pattern.data() + pattern.size(), text.data(), text.data() + text.size());
}

struct Regex::Impl {
    std::regex expression;
};

namespace {

std::string with_dot_matching_newlines(std::string_view pattern) {
    std::string out;
    bool escaped = false;
    bool in_class = false;
    for (const char c : pattern) {
        if (escaped) {
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '[') {
            in_class = true;
        } else if (c == ']') {
            in_class = false;
        } else if (c == '.' && !in_class) {
            out += "[\\s\\S]";
            continue;
        }
        out.push_back(c);
    }
    return out;
}

}

Regex::Regex(std::string_view pattern, unsigned flags) : impl_(std::make_unique<Impl>()) {
    auto grammar = std::regex_constants::ECMAScript;
    if ((flags & static_cast<unsigned>(Flag::icase)) != 0) {
        grammar |= std::regex_constants::icase;
    }
    if ((flags & static_cast<unsigned>(Flag::multiline)) != 0) {
        grammar |= std::regex_constants::multiline;
    }
    const std::string expanded = (flags & static_cast<unsigned>(Flag::dotall)) != 0
                                     ? with_dot_matching_newlines(pattern)
                                     : std::string(pattern);
    impl_->expression = std::regex(expanded, grammar);
}

Regex::Regex(Regex&&) noexcept = default;
Regex& Regex::operator=(Regex&&) noexcept = default;
Regex::~Regex() = default;

bool Regex::search(std::string_view value) const {
    return std::regex_search(value.begin(), value.end(), impl_->expression);
}

bool Regex::matches(std::string_view value) const {
    return std::regex_match(value.begin(), value.end(), impl_->expression);
}

std::string to_hex(std::string_view bytes, std::string_view separator) {
    std::string out;
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        if (index != 0) {
            out += separator;
        }
        detail::append_hex_byte(out, static_cast<unsigned char>(bytes[index]));
    }
    return out;
}

namespace {

int nibble(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

}

std::string from_hex(std::string_view hex) {
    std::string digits;
    for (const char c : hex) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            digits.push_back(c);
        }
    }
    if (digits.size() % 2 != 0) {
        throw std::invalid_argument("from_hex: an odd number of digits");
    }
    std::string out;
    out.reserve(digits.size() / 2);
    for (std::size_t index = 0; index < digits.size(); index += 2) {
        const int high = nibble(digits[index]);
        const int low = nibble(digits[index + 1]);
        if (high < 0 || low < 0) {
            throw std::invalid_argument("from_hex: not a hexadecimal digit at position " +
                                        std::to_string(index));
        }
        out.push_back(static_cast<char>(high * 16 + low));
    }
    return out;
}

}
