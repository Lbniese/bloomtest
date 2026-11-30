#pragma once

#include <cstdint>
#include <source_location>
#include <string_view>

namespace bloom::test {

struct SourceLocation {
    std::string_view file;
    std::uint32_t line = 0;
    std::string_view function;

    static constexpr SourceLocation current(
        std::source_location where = std::source_location::current()) noexcept {
        return SourceLocation{where.file_name(), static_cast<std::uint32_t>(where.line()),
                              where.function_name()};
    }

    constexpr bool valid() const noexcept { return !file.empty(); }
};

}
