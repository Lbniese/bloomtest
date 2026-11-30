#pragma once

#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <ostream>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <variant>

namespace bloom::test {

template <class T>
struct Printer;

template <class T>
inline void print(std::string& out, const T& value);

namespace detail {

template <class T>
using bare_t = std::remove_cv_t<std::remove_reference_t<T>>;

template <class T>
concept character = std::same_as<T, char> || std::same_as<T, wchar_t> || std::same_as<T, char8_t> ||
                     std::same_as<T, char16_t> || std::same_as<T, char32_t>;

template <class T>
concept string_like =
    std::same_as<bare_t<T>, std::string> || std::same_as<bare_t<T>, std::string_view> ||
    (std::is_pointer_v<bare_t<T>> &&
     std::same_as<std::remove_cv_t<std::remove_pointer_t<bare_t<T>>>, char>) ||
    (std::is_array_v<bare_t<T>> &&
     std::same_as<std::remove_cv_t<std::remove_extent_t<bare_t<T>>>, char>);

template <class T>
concept pair_or_tuple = requires {
    typename std::tuple_size<T>::type;
    { std::tuple_size<T>::value } -> std::convertible_to<std::size_t>;
};

template <class T>
concept optional_like = requires {
    typename T::value_type;
    requires std::same_as<T, std::optional<typename T::value_type>>;
};

template <class T>
struct smart_pointer_traits {
    static constexpr bool value = false;
};

template <class T, class D>
struct smart_pointer_traits<std::unique_ptr<T, D>> {
    static constexpr bool value = true;
    using element = T;
};

template <class T>
struct smart_pointer_traits<std::shared_ptr<T>> {
    static constexpr bool value = true;
    using element = T;
};

template <class T>
struct smart_pointer_traits<std::weak_ptr<T>> {
    static constexpr bool value = true;
    using element = T;
};

template <class T>
concept smart_pointer = smart_pointer_traits<T>::value;

template <class T>
struct variant_traits {
    static constexpr bool value = false;
};

template <class... Alternatives>
struct variant_traits<std::variant<Alternatives...>> {
    static constexpr bool value = true;
};

template <class T>
concept variant_like = variant_traits<T>::value;

template <class T>
concept map_like = requires {
    typename T::key_type;
    typename T::mapped_type;
    typename T::value_type;
    requires std::same_as<typename T::value_type,
                          std::pair<const typename T::key_type, typename T::mapped_type>>;
};

template <class T>
concept streamable = requires(std::ostream& stream, const T& value) { stream << value; };

void escape_into(std::string& out, std::string_view text) noexcept;

std::string type_name(const std::type_info& type);

constexpr std::string_view kNullText = "nullptr";

inline std::string_view c_string_text(const char* text) noexcept {
    return text != nullptr ? std::string_view(text) : std::string_view("\0", 1);
}

inline void append_quoted(std::string& out, std::string_view text) {
    out.push_back('"');
    escape_into(out, text);
    out.push_back('"');
}

template <class T>
inline void append_integer(std::string& out, T value) {

    using wide_t = std::conditional_t<std::is_signed_v<T>, long long, unsigned long long>;
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, static_cast<wide_t>(value));
    out.append(buffer, result.ptr);
}

template <class T>
inline void append_float(std::string& out, T value) {
    char buffer[512];
    const auto fixed = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed);
    if (fixed.ec == std::errc{} && fixed.ptr - buffer <= 20) {
        out.append(buffer, fixed.ptr);
        return;
    }
    const auto general = std::to_chars(buffer, buffer + sizeof buffer, value);
    out.append(buffer, general.ptr);
}

inline void append_address(std::string& out, std::uintptr_t address) {
    char buffer[32];
    out.append("0x");
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, address, 16);
    out.append(buffer, result.ptr);
}

template <class T>
inline void append_hex_byte(std::string& out, T byte) {
    char buffer[4];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, static_cast<unsigned>(byte), 16);
    if (result.ptr - buffer == 1) {
        out.push_back('0');
    }
    out.append(buffer, result.ptr);
}

template <class T>
void print_default(std::string& out, const T& value) {
    using U = bare_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
        out += value ? "true" : "false";
    } else if constexpr (std::is_same_v<U, char>) {
        out.push_back('\'');
        escape_into(out, std::string_view(&value, 1));
        out.push_back('\'');
    } else if constexpr (character<U>) {
        out.append("U+");
        append_hex_byte(out, static_cast<std::uint32_t>(value));
    } else if constexpr (std::is_same_v<U, std::byte>) {
        out.append("0x");
        append_hex_byte(out, static_cast<unsigned>(value));
    } else if constexpr (std::is_integral_v<U>) {
        append_integer(out, value);
    } else if constexpr (std::is_floating_point_v<U>) {
        append_float(out, value);
    } else if constexpr (std::is_same_v<U, std::nullptr_t>) {
        out.append("nullptr");
    } else if constexpr (std::is_enum_v<U>) {
        append_integer(out, static_cast<std::underlying_type_t<U>>(value));
    } else if constexpr (string_like<U>) {
        if constexpr (std::is_pointer_v<U>) {
            if (value == nullptr) {
                out.append(kNullText);
            } else {
                append_quoted(out, value);
            }
        } else {
            append_quoted(out, std::string_view(value));
        }
    } else if constexpr (std::is_pointer_v<U>) {
        append_address(out, reinterpret_cast<std::uintptr_t>(value));
    } else if constexpr (std::same_as<U, std::filesystem::path>) {

        append_quoted(out, value.generic_string());
    } else if constexpr (std::same_as<U, std::error_code>) {

        if (value) {
            out.append(value.message());
            out.append(" (");
            out.append(value.category().name());
            out.push_back(':');
            append_integer(out, value.value());
            out.push_back(')');
        } else {
            out.append("no error");
        }
    } else if constexpr (optional_like<U>) {
        if (value.has_value()) {
            out.append("some(");
            bloom::test::print(out, *value);
            out.push_back(')');
        } else {
            out.append("none");
        }
    } else if constexpr (smart_pointer<U>) {
        if constexpr (std::same_as<U, std::weak_ptr<typename U::element_type>>) {
            if (const auto locked = value.lock()) {
                bloom::test::print(out, *locked);
            } else {
                out.append("expired");
            }
        } else if (value) {
            bloom::test::print(out, *value);
        } else {
            out.append("null");
        }
    } else if constexpr (variant_like<U>) {
        if (value.valueless_by_exception()) {
            out.append("<valueless>");
        } else {
            out.push_back('<');
            std::visit([&out](const auto& alternative) { bloom::test::print(out, alternative); }, value);
            out.push_back('>');
        }
    } else if constexpr (pair_or_tuple<U>) {
        out.push_back('(');
        std::apply(
            [&out](const auto&... items) {
                std::size_t index = 0;
                ((bloom::test::print(out, items), out.append(++index < sizeof...(items) ? ", " : "")),
                 ...);
            },
            value);
        out.push_back(')');
    } else if constexpr (map_like<U>) {
        out.push_back('{');
        bool first = true;
        for (const auto& [key, mapped] : value) {
            if (!first) {
                out.append(", ");
            }
            first = false;
            bloom::test::print(out, key);
            out.append(": ");
            bloom::test::print(out, mapped);
        }
        out.push_back('}');
    } else if constexpr (std::ranges::input_range<U>) {
        static_assert(!std::same_as<std::ranges::range_value_t<U>, U>,
                      "a range whose elements have its own type would print forever; specialize "
                      "bloom::test::Printer for it");
        out.push_back('[');
        bool first = true;
        for (auto&& item : value) {
            if (!first) {
                out.append(", ");
            }
            first = false;

            const std::ranges::range_value_t<U>& element = item;
            bloom::test::print(out, element);
        }
        out.push_back(']');
    } else if constexpr (std::is_base_of_v<std::exception, U>) {
        out.append(type_name(typeid(value)));
        out.append(": ");
        out.append(value.what());
    } else if constexpr (streamable<U>) {
        std::ostringstream stream;
        stream << value;
        out.append(stream.str());
    } else {
        out.push_back('{');
        out.append(type_name(typeid(U)));
        out.push_back('}');
    }
}

}

template <class T>
struct Printer {
    static void print(std::string& out, const T& value) { detail::print_default(out, value); }
};

template <class T>
inline void print(std::string& out, const T& value) {
    Printer<detail::bare_t<T>>::print(out, value);
}

template <class T>
inline std::string to_string(const T& value) {
    std::string out;
    print(out, value);
    return out;
}

struct Escaped {
    std::string_view text;
};

[[nodiscard]] inline Escaped escaped(std::string_view text) noexcept { return Escaped{text}; }

template <class Range>
class Hex {
public:
    using value_type = std::ranges::range_value_t<Range>;

    Hex(Range range, std::string_view separator) noexcept : range_(std::move(range)), separator_(separator) {
        static_assert((std::is_integral_v<value_type> || std::is_same_v<value_type, std::byte>) &&
                          sizeof(value_type) == 1,
                      "hex() takes a range of byte-sized integers or std::byte");
    }

    void print(std::string& out) const {
        bool first = true;
        for (const auto& item : range_) {
            if (!first) {
                out.append(separator_);
            }
            first = false;
            detail::append_hex_byte(out, static_cast<unsigned char>(item));
        }
    }

private:
    Range range_;
    std::string_view separator_;
};

template <class Range>
struct Printer<Hex<Range>> {
    static void print(std::string& out, const Hex<Range>& value) { value.print(out); }
};

template <class Range>
[[nodiscard]] auto hex(Range&& range, std::string_view separator = "") noexcept {
    return Hex<std::decay_t<Range>>(std::forward<Range>(range), separator);
}

template <class T, std::size_t N>
[[nodiscard]] auto hex(const T (&array)[N], std::string_view separator = "") noexcept {
    return Hex<std::span<const T, N>>(std::span<const T, N>(array), separator);
}

template <class T>
[[nodiscard]] auto bytes(const T& object) noexcept {
    return hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(&object), sizeof(T)), " ");
}

template <class T>
inline void write(std::string& out, const T& value) {
    using U = detail::bare_t<T>;
    if constexpr (std::same_as<U, Escaped>) {
        detail::append_quoted(out, value.text);
    } else if constexpr (detail::string_like<U>) {
        if constexpr (std::is_pointer_v<U>) {
            out.append(value != nullptr ? std::string_view(value) : detail::kNullText);
        } else {
            out.append(value);
        }
    } else if constexpr (std::same_as<U, char>) {
        out.push_back(value);
    } else {
        print(out, value);
    }
}

}
