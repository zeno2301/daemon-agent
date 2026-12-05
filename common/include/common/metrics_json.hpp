#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "common/metrics.hpp"

namespace daemon_agent {

// Serialises a metrics snapshot to a compact JSON document.
//
// Implemented by hand (no external dependency) and appends into a single
// pre-reserved string to keep allocations low.
inline std::string toJson(const MetricsSnapshot& snapshot);

namespace detail {

inline void appendKey(std::string& out, const char* key) {
    out += '"';
    out += key;
    out += "\":";
}

inline void appendU64Field(std::string& out, const char* key, std::uint64_t value,
                           bool& first) {
    if (!first) {
        out += ',';
    }
    first = false;
    appendKey(out, key);
    out += std::to_string(value);
}

inline void appendDoubleField(std::string& out, const char* key, double value,
                              bool& first) {
    if (!first) {
        out += ',';
    }
    first = false;
    appendKey(out, key);
    out += std::to_string(value);
}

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

inline void appendStringField(std::string& out, const char* key,
                              std::string_view value, bool& first) {
    if (!first) {
        out += ',';
    }
    first = false;
    appendKey(out, key);
    appendJsonString(out, value);
}

inline void appendCpuTimes(std::string& out, const CpuTimes& times) {
    out += '{';
    bool first = true;
    appendU64Field(out, "user", times.user, first);
    appendU64Field(out, "nice", times.nice, first);
    appendU64Field(out, "system", times.system, first);
    appendU64Field(out, "idle", times.idle, first);
    appendU64Field(out, "iowait", times.iowait, first);
    appendU64Field(out, "irq", times.irq, first);
    appendU64Field(out, "softirq", times.softirq, first);
    appendU64Field(out, "steal", times.steal, first);
    out += '}';
}

}  // namespace detail

inline std::string toJson(const MetricsSnapshot& snapshot) {
    std::string out;
    out.reserve(512);
    out += '{';

    // CPU
    out += "\"cpu\":{\"aggregate\":";
    detail::appendCpuTimes(out, snapshot.cpu.aggregate);
    out += ",\"cores\":[";
    for (std::size_t i = 0; i < snapshot.cpu.cores.size(); ++i) {
        if (i != 0) {
            out += ',';
        }
        detail::appendCpuTimes(out, snapshot.cpu.cores[i]);
    }
    out += "]}";

    // Memory
    out += ",\"memory\":{";
    {
        bool first = true;
        detail::appendU64Field(out, "total_kb", snapshot.memory.total_kb, first);
        detail::appendU64Field(out, "free_kb", snapshot.memory.free_kb, first);
        detail::appendU64Field(out, "available_kb", snapshot.memory.available_kb,
                               first);
        detail::appendU64Field(out, "buffers_kb", snapshot.memory.buffers_kb,
                               first);
        detail::appendU64Field(out, "cached_kb", snapshot.memory.cached_kb, first);
        detail::appendU64Field(out, "swap_total_kb",
                               snapshot.memory.swap_total_kb, first);
        detail::appendU64Field(out, "swap_free_kb", snapshot.memory.swap_free_kb,
                               first);
    }
    out += '}';

    // Network
    out += ",\"network\":{\"interfaces\":[";
    for (std::size_t i = 0; i < snapshot.network.interfaces.size(); ++i) {
        const NetInterfaceMetrics& iface = snapshot.network.interfaces[i];
        if (i != 0) {
            out += ',';
        }
        out += '{';
        bool first = true;
        detail::appendStringField(out, "name", iface.name, first);
        detail::appendU64Field(out, "rx_bytes", iface.rx_bytes, first);
        detail::appendU64Field(out, "rx_packets", iface.rx_packets, first);
        detail::appendU64Field(out, "tx_bytes", iface.tx_bytes, first);
        detail::appendU64Field(out, "tx_packets", iface.tx_packets, first);
        out += '}';
    }
    out += "]}";

    // Load average and uptime
    out += ",\"load\":{";
    {
        bool first = true;
        detail::appendDoubleField(out, "load1", snapshot.load.load1, first);
        detail::appendDoubleField(out, "load5", snapshot.load.load5, first);
        detail::appendDoubleField(out, "load15", snapshot.load.load15, first);
        detail::appendU64Field(out, "uptime_seconds",
                               snapshot.load.uptime_seconds, first);
    }
    out += '}';

    out += '}';
    return out;
}

}  // namespace daemon_agent
