#pragma once

#include <cstdint>
#include <string_view>

namespace daemon_agent {

enum class LogLevel {
    Unknown = 0,
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Fatal,
};

inline std::string_view toString(LogLevel level) {
    switch (level) {
        case LogLevel::Trace:
            return "TRACE";
        case LogLevel::Debug:
            return "DEBUG";
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
        case LogLevel::Fatal:
            return "FATAL";
        case LogLevel::Unknown:
            break;
    }
    return "UNKNOWN";
}

// A parsed network log line.
//
// Every string field is a non-owning view into the source buffer the record was
// parsed from, so a LogRecord is only valid while that buffer is alive. Keeping
// the fields as views is what makes parsing allocation-free.
struct LogRecord {
    std::string_view timestamp;
    LogLevel level = LogLevel::Unknown;
    std::string_view component;    // contents of the [ ... ] tag
    std::string_view source;       // e.g. "10.0.0.1:443"
    std::string_view destination;  // e.g. "10.0.0.2:51234"
    std::string_view status;       // e.g. "200"
    std::uint64_t bytes = 0;
    bool valid = false;
};

}  // namespace daemon_agent
