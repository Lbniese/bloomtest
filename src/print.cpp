#include "utf8.hpp"

#include <bloomtest/print.hpp>

#include <cstdlib>
#include <memory>

#if defined(__GNUG__)
#include <cxxabi.h>
#endif

namespace bloom::test::detail {

void escape_into(std::string& out, std::string_view text) noexcept {
    for (std::size_t index = 0; index < text.size();) {
        const auto byte = static_cast<unsigned char>(text[index]);
        const std::size_t length = utf8_sequence(text, index);
        if (length != 0) {

            out.append(text.substr(index, length));
            index += length;
            continue;
        }
        switch (byte) {
            case '"':
                out.append("\\\"");
                break;
            case '\\':
                out.append("\\\\");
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
                if (byte < 0x20 || byte == 0x7F || byte >= 0x80) {
                    append_hex_byte(out += "\\x", byte);
                } else {
                    out.push_back(static_cast<char>(byte));
                }
                break;
        }
        ++index;
    }
}

std::string type_name(const std::type_info& type) {
#if defined(__GNUG__)
    int status = 0;
    std::unique_ptr<char, void (*)(void*)> demangled(
        abi::__cxa_demangle(type.name(), nullptr, nullptr, &status), std::free);
    if (status == 0 && demangled) {
        return std::string(demangled.get());
    }
#endif
    return type.name();
}

}
