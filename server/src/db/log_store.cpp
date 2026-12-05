#include "db/log_store.hpp"

#include <exception>
#include <utility>

namespace daemon_agent {

LogStore::LogStore(std::string connection_string)
    : connection_string_(std::move(connection_string)) {}

LogStore::~LogStore() = default;

bool LogStore::connect(std::string& error) {
    try {
        connection_ = std::make_unique<pqxx::connection>(connection_string_);
        if (!connection_->is_open()) {
            connection_.reset();
            error = "connection is not open";
            return false;
        }
    } catch (const std::exception& e) {
        connection_.reset();
        error = e.what();
        return false;
    }
    return true;
}

bool LogStore::ensureSchema(std::string& error) {
    if (!connection_) {
        error = "not connected";
        return false;
    }
    try {
        pqxx::work txn(*connection_);
        txn.exec(
            "CREATE TABLE IF NOT EXISTS network_logs ("
            "  id          BIGSERIAL PRIMARY KEY,"
            "  ts          TIMESTAMPTZ NOT NULL DEFAULT now(),"
            "  host        TEXT        NOT NULL,"
            "  log_time    TEXT,"
            "  level       TEXT,"
            "  component   TEXT,"
            "  source      TEXT,"
            "  destination TEXT,"
            "  status      TEXT,"
            "  bytes       BIGINT      NOT NULL DEFAULT 0"
            ")");
        txn.exec(
            "CREATE INDEX IF NOT EXISTS network_logs_ts_idx "
            "ON network_logs (ts DESC)");
        txn.exec(
            "CREATE INDEX IF NOT EXISTS network_logs_level_ts_idx "
            "ON network_logs (level, ts DESC)");
        txn.exec(
            "CREATE TABLE IF NOT EXISTS network_logs_rollup_1m ("
            "  bucket      TIMESTAMPTZ NOT NULL,"
            "  host        TEXT        NOT NULL,"
            "  level       TEXT        NOT NULL,"
            "  log_count   BIGINT      NOT NULL DEFAULT 0,"
            "  total_bytes BIGINT      NOT NULL DEFAULT 0,"
            "  PRIMARY KEY (bucket, host, level)"
            ")");
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

bool LogStore::insertLogs(const std::string& host,
                          const std::vector<LogEntry>& entries,
                          std::string& error) {
    if (!connection_) {
        error = "not connected";
        return false;
    }
    if (entries.empty()) {
        return true;
    }
    try {
        pqxx::work txn(*connection_);
        for (const LogEntry& entry : entries) {
            txn.exec_params(
                "INSERT INTO network_logs "
                "  (host, log_time, level, component, source, destination, "
                "   status, bytes) "
                "VALUES ($1, $2, $3, $4, $5, $6, $7, $8)",
                host, entry.timestamp, entry.level, entry.component,
                entry.source, entry.destination, entry.status,
                static_cast<long long>(entry.bytes));

            txn.exec_params(
                "INSERT INTO network_logs_rollup_1m "
                "  (bucket, host, level, log_count, total_bytes) "
                "VALUES (date_trunc('minute', now()), $1, $2, 1, $3) "
                "ON CONFLICT (bucket, host, level) DO UPDATE SET "
                "  log_count   = network_logs_rollup_1m.log_count + 1, "
                "  total_bytes = network_logs_rollup_1m.total_bytes + "
                "                EXCLUDED.total_bytes",
                host, entry.level, static_cast<long long>(entry.bytes));
        }
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

}  // namespace daemon_agent
