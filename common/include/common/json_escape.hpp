#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace daemon_agent {
namespace detail {

// Appends `value` to `out` as a quoted, escaped JSON string literal (including
// the surrounding double quotes). Control characters below 0x20 are emitted as
// \u00XX escapes, matching the JSON string grammar.
inline void appendJsonString(std::string& out, std::string_view value) {
    static const char kHex[] = "0123456789abcdef";
    out += '"';
    for (unsigned char c : value) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '	':
                out += "\t";
                break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out += kHex[(c >> 4) & 0x0F];
                    out += kHex[c & 0x0F];
                } else {
                    out += c;
                }
                break;
        }
    }
    out += '"';
}

// Returns `value` escaped for use *inside* a JSON string, without the
// surrounding quotes. Handy when a string is assembled by concatenation.
inline std::string escapeJson(std::string_view value) {
    std::string out;
    out.reserve(value.size() + 2);
    // appendJsonString emits the value as a quoted JSON string literal; strip
    // the surrounding quotes so the result can be embedded inside a JSON string
    // that the caller assembles itself (e.g. an object member).
    appendJsonString(out, value);
    if (out.size() >= 2) {
        out.erase(0, 1);
        out.erase(out.size() - 1);
    }
    return out;
}

}  // namespace detail
}  // namespace daemon_agent
