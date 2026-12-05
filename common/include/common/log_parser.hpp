#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "common/log_record.hpp"

namespace daemon_agent {

// Allocation-free parser for whitespace-delimited network log lines:
//
//   2026-12-05T10:15:30Z INFO  [net] 10.0.0.1:443 -> 10.0.0.2:51234 200 1024
//
// A single pass is made over each line and every field is exposed as a
// std::string_view into the original buffer, so no memory is allocated while
// parsing (aside from growing the output vector of the batch API).
class LogParser {
public:
    // Parses one line into `out`. Returns true for a well-formed record
    // (a non-empty timestamp and a recognised level).
    bool parseLine(std::string_view line, LogRecord& out) const;

    // Parses every line in `buffer`, appending the valid records to `out`.
    // Returns the number of records parsed.
    std::size_t parse(std::string_view buffer,
                      std::vector<LogRecord>& out) const;
};

namespace detail {

inline bool isSpace(char c) {
    return c == ' ' || c == '	' || c == '\r' || c == '\n';
}

// Extracts the next whitespace-separated token, advancing the view.
inline std::string_view nextToken(std::string_view& sv) {
    while (!sv.empty() && isSpace(sv.front())) {
        sv.remove_prefix(1);
    }
    std::size_t length = 0;
    while (length < sv.size() && !isSpace(sv[length])) {
        ++length;
    }
    std::string_view token = sv.substr(0, length);
    sv.remove_prefix(length);
    return token;
}

// Extracts the next line (without the trailing newline) from `content`.
inline std::string_view nextLine(std::string_view& content) {
    std::size_t pos = content.find('\n');
    if (pos == std::string_view::npos) {
        std::string_view line = content;
        content = std::string_view{};
        return line;
    }
    std::string_view line = content.substr(0, pos);
    content.remove_prefix(pos + 1);
    return line;
}

inline std::uint64_t parseU64(std::string_view sv) {
    std::uint64_t value = 0;
    for (char c : sv) {
        if (c < '0' || c > '9') {
            break;
        }
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return value;
}

inline char toUpper(char c) {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

inline bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (toUpper(a[i]) != toUpper(b[i])) {
            return false;
        }
    }
    return true;
}

inline LogLevel parseLevel(std::string_view sv) {
    if (equalsIgnoreCase(sv, "TRACE")) {
        return LogLevel::Trace;
    }
    if (equalsIgnoreCase(sv, "DEBUG")) {
        return LogLevel::Debug;
    }
    if (equalsIgnoreCase(sv, "INFO")) {
        return LogLevel::Info;
    }
    if (equalsIgnoreCase(sv, "WARN") || equalsIgnoreCase(sv, "WARNING")) {
        return LogLevel::Warn;
    }
    if (equalsIgnoreCase(sv, "ERROR")) {
        return LogLevel::Error;
    }
    if (equalsIgnoreCase(sv, "FATAL")) {
        return LogLevel::Fatal;
    }
    return LogLevel::Unknown;
}

inline std::string_view stripBrackets(std::string_view sv) {
    if (sv.size() >= 2 && sv.front() == '[' && sv.back() == ']') {
        sv.remove_prefix(1);
        sv.remove_suffix(1);
    }
    return sv;
}

}  // namespace detail

inline bool LogParser::parseLine(std::string_view line, LogRecord& out) const {
    out = LogRecord{};

    std::string_view rest = line;
    out.timestamp = detail::nextToken(rest);
    if (out.timestamp.empty()) {
        return false;
    }

    out.level = detail::parseLevel(detail::nextToken(rest));
    out.component = detail::stripBrackets(detail::nextToken(rest));
    out.source = detail::nextToken(rest);

    // The optional network section: "-> <destination> <status> <bytes>".
    std::string_view arrow = detail::nextToken(rest);
    if (arrow == "->") {
        out.destination = detail::nextToken(rest);
        out.status = detail::nextToken(rest);
        out.bytes = detail::parseU64(detail::nextToken(rest));
    }

    out.valid = (out.level != LogLevel::Unknown);
    return out.valid;
}

inline std::size_t LogParser::parse(std::string_view buffer,
                                    std::vector<LogRecord>& out) const {
    std::size_t count = 0;
    while (!buffer.empty()) {
        std::string_view line = detail::nextLine(buffer);
        LogRecord record;
        if (parseLine(line, record)) {
            out.push_back(record);
            ++count;
        }
    }
    return count;
}

}  // namespace daemon_agent
