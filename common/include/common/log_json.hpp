#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "common/log_record.hpp"

namespace daemon_agent {

// Serialises a parsed log record to a compact JSON object.
//
// The record holds non-owning views, so the resulting string owns all data and
// remains valid after the source buffer is released.
inline std::string toJson(const LogRecord& record);

namespace detail {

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

inline void appendLogField(std::string& out, const char* key,
                           std::string_view value, bool& first) {
    if (!first) {
        out += ',';
    }
    first = false;
    out += '"';
    out += key;
    out += "\":";
    appendJsonString(out, value);
}

}  // namespace detail

inline std::string toJson(const LogRecord& record) {
    std::string out;
    out.reserve(160);
    out += '{';
    bool first = true;
    detail::appendLogField(out, "timestamp", record.timestamp, first);
    detail::appendLogField(out, "level", toString(record.level), first);
    detail::appendLogField(out, "component", record.component, first);
    detail::appendLogField(out, "source", record.source, first);
    detail::appendLogField(out, "destination", record.destination, first);
    detail::appendLogField(out, "status", record.status, first);

    if (!first) {
        out += ',';
    }
    out += "\"bytes\":";
    out += std::to_string(record.bytes);
    out += '}';
    return out;
}

// Serialises a batch of records as a JSON array.
inline std::string toJsonArray(const std::vector<LogRecord>& records) {
    std::string out;
    out.reserve(records.size() * 160 + 2);
    out += '[';
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (i != 0) {
            out += ',';
        }
        out += toJson(records[i]);
    }
    out += ']';
    return out;
}

}  // namespace daemon_agent
