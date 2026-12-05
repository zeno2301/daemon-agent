#include "db/log_store.hpp"

#include <exception>
#include <string_view>
#include <utility>

namespace daemon_agent {
namespace {

// Bounds stored text fields to keep individual rows small.
constexpr std::size_t kMaxFieldLength = 512;

std::string limitLength(std::string_view value) {
    if (value.size() <= kMaxFieldLength) {
        return std::string(value);
    }
    return std::string(value.substr(0, kMaxFieldLength));
}

// Accepts only strings shaped like an ISO-8601 date/time (YYYY-MM-DD...). Any
// other value is stored as NULL instead of failing the whole batch when
// PostgreSQL rejects the cast.
bool looksLikeTimestamp(std::string_view value) {
    if (value.size() < 10) {
        return false;
    }
    const std::size_t digit_positions[] = {0, 1, 2, 3, 5, 6, 8, 9};
    for (std::size_t i : digit_positions) {
        if (value[i] < '0' || value[i] > '9') {
            return false;
        }
    }
    return value[4] == '-' && value[7] == '-';
}

}  // namespace

LogStore::LogStore(std::string connection_string)
    : connection_string_(std::move(connection_string)) {}

LogStore::~LogStore() = default;

bool LogStore::connect(std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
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
    std::lock_guard<std::mutex> lock(mutex_);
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
            "  log_time    TIMESTAMPTZ,"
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
    if (entries.empty()) {
        return true;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connection_) {
        error = "not connected";
        return false;
    }
    try {
        pqxx::work txn(*connection_);
        for (const LogEntry& entry : entries) {
            const std::string level = limitLength(entry.level);
            const std::string log_time =
                looksLikeTimestamp(entry.timestamp)
                    ? limitLength(entry.timestamp)
                    : std::string();
            txn.exec_params(
                "INSERT INTO network_logs "
                "  (host, log_time, level, component, source, destination, "
                "   status, bytes) "
                "VALUES ($1, NULLIF($2, '')::timestamptz, $3, $4, $5, $6, $7, "
                "        $8)",
                host, log_time, level, limitLength(entry.component),
                limitLength(entry.source), limitLength(entry.destination),
                limitLength(entry.status),
                static_cast<long long>(entry.bytes));

            txn.exec_params(
                "INSERT INTO network_logs_rollup_1m "
                "  (bucket, host, level, log_count, total_bytes) "
                "VALUES (date_trunc('minute', now()), $1, $2, 1, $3) "
                "ON CONFLICT (bucket, host, level) DO UPDATE SET "
                "  log_count   = network_logs_rollup_1m.log_count + 1, "
                "  total_bytes = network_logs_rollup_1m.total_bytes + "
                "                EXCLUDED.total_bytes",
                host, level, static_cast<long long>(entry.bytes));
        }
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

bool LogStore::purgeOlderThan(int days, std::string& error) {
    if (days <= 0) {
        return true;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connection_) {
        error = "not connected";
        return false;
    }
    try {
        pqxx::work txn(*connection_);
        txn.exec_params(
            "DELETE FROM network_logs "
            "WHERE ts < now() - make_interval(days => $1)",
            days);
        txn.exec_params(
            "DELETE FROM network_logs_rollup_1m "
            "WHERE bucket < now() - make_interval(days => $1)",
            days);
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

}  // namespace daemon_agent
