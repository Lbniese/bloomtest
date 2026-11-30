#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bloom::test::detail {

inline std::size_t utf8_sequence(std::string_view text, std::size_t index) noexcept {
    const auto lead = static_cast<unsigned char>(text[index]);
    std::size_t length = 0;
    if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
    } else if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
    } else {
        return 0;
    }
    if (index + length > text.size()) {
        return 0;
    }
    std::uint32_t point = lead & (0xFFu >> (length + 1));
    for (std::size_t offset = 1; offset < length; ++offset) {
        const auto byte = static_cast<unsigned char>(text[index + offset]);
        if ((byte & 0xC0) != 0x80) {
            return 0;
        }
        point = (point << 6) | (byte & 0x3F);
    }
    const bool overlong = (length == 3 && point < 0x800) || (length == 4 && point < 0x10000);
    const bool surrogate = length == 3 && point >= 0xD800 && point <= 0xDFFF;
    if (overlong || surrogate || point > 0x10FFFF) {
        return 0;
    }
    return length;
}

}
