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
    return number > 0.0 ? static_cast<std::uint64_t>(number) : 0;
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
        LogEntry entry;
        entry.timestamp = readString(item, "timestamp");
        entry.level = readString(item, "level");
        entry.component = readString(item, "component");
        entry.source = readString(item, "source");
        entry.destination = readString(item, "destination");
        entry.status = readString(item, "status");
        entry.bytes = readBytes(item, "bytes");
        out.push_back(std::move(entry));
    }
    return true;
}

}  // namespace daemon_agent
