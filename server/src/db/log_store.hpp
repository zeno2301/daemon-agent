#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <pqxx/pqxx>

namespace daemon_agent {

// A network log record with owned string fields.
struct LogEntry {
    std::string timestamp;
    std::string level;
    std::string component;
    std::string source;
    std::string destination;
    std::string status;
    std::uint64_t bytes = 0;
};

// Persists network log records into PostgreSQL and maintains a one-minute
// count/bytes rollup. Thread-safe: the single libpqxx connection is guarded by
// a mutex. All methods report failures through `error`.
class LogStore {
public:
    explicit LogStore(std::string connection_string);
    ~LogStore();

    LogStore(const LogStore&) = delete;
    LogStore& operator=(const LogStore&) = delete;

    bool connect(std::string& error);
    bool ensureSchema(std::string& error);

    // Inserts all `entries` for `host` inside a single transaction.
    bool insertLogs(const std::string& host,
                    const std::vector<LogEntry>& entries,
                    std::string& error);

    // Deletes logs and rollups older than `days` days.
    bool purgeOlderThan(int days, std::string& error);

private:
    std::string connection_string_;
    std::unique_ptr<pqxx::connection> connection_;
    std::mutex mutex_;
};

}  // namespace daemon_agent
