#include "ingest/logs.hpp"

#include <cstdint>
#include <utility>

namespace daemon_agent {
namespace {

std::string readString(const json::Value& object, const char* key) {
    const json::Value* value = object.find(key);
    if (value == nullptr || !value->isString()) {
        return {};
    }
    return value->asString();
}

std::uint64_t readBytes(const json::Value& object, const char* key) {
    const json::Value* value = object.find(key);
    if (value == nullptr || !value->isNumber()) {
        return 0;
    }
    const double number = value->asNumber();
    if (number <= 0.0) {
        return 0;
    }
    if (number >= 9.0e18) {
        return static_cast<std::uint64_t>(9.0e18);
    }
    return static_cast<std::uint64_t>(number);
}

}  // namespace

bool parseLogEntries(const json::Value& document,
                     std::vector<LogEntry>& out,
                     std::string& error) {
    if (!document.isArray()) {
        error = "expected a JSON array of log records";
        return false;
    }
    for (const json::Value& item : document.asArray()) {
        if (!item.isObject()) {
            error = "log record must be a JSON object";
            return false;
        }
        if (out.size() >= kMaxLogEntriesPerRequest) {
            error = "too many log records in one request";
            return false;
        }
        LogEntry entry;
        entry.timestamp = readString(item, "timestamp");
        entry.level = readString(item, "level");
        entry.component = readString(item, "component");
        entry.source = readString(item, "source");
        entry.destination = readString(item, "destination");
        entry.status = readString(item, "status");
        entry.bytes = readBytes(item, "bytes");

        // A record without a timestamp or level is considered malformed.
        if (entry.timestamp.empty() || entry.level.empty()) {
            error = "log record is missing timestamp or level";
            return false;
        }
        out.push_back(std::move(entry));
    }
    return true;
}

}  // namespace daemon_agent
