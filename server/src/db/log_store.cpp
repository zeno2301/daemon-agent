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

// Validates an ISO-8601 date/time string (optionally with a time, fractional
// seconds and a timezone). Only fully valid values are passed to PostgreSQL;
// anything else is stored as NULL. This prevents a single malformed timestamp
// from failing the ::timestamptz cast and aborting the whole batch.
bool looksLikeTimestamp(std::string_view value) {
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    // Reads exactly `count` decimal digits at `pos` into `out`.
    auto readDigits = [&value, &isDigit](std::size_t pos, std::size_t count,
                                         int& out) {
        int n = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (pos + i >= value.size() || !isDigit(value[pos + i])) {
                return false;
            }
            n = n * 10 + (value[pos + i] - '0');
        }
        out = n;
        return true;
    };

    // Date: YYYY-MM-DD.
    int year = 0;
    int month = 0;
    int day = 0;
    if (!readDigits(0, 4, year) || value.size() < 10) {
        return false;
    }
    if (value[4] != '-' || value[7] != '-') {
        return false;
    }
    if (!readDigits(5, 2, month) || !readDigits(8, 2, day)) {
        return false;
    }
    if (month < 1 || month > 12 || day < 1) {
        return false;
    }
    static const int kDaysInMonth[] = {31, 28, 31, 30, 31, 30,
                                       31, 31, 30, 31, 30, 31};
    int max_day = kDaysInMonth[month - 1];
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (month == 2 && leap) {
        max_day = 29;
    }
    if (day > max_day) {
        return false;
    }

    std::size_t pos = 10;
    if (pos == value.size()) {
        return true;  // date only
    }

    // Time separator: 'T' (ISO-8601) or ' ' (PostgreSQL leniency).
    if (value[pos] != 'T' && value[pos] != ' ') {
        return false;
    }
    ++pos;

    // HH:MM:SS.
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (!readDigits(pos, 2, hour) || pos + 2 >= value.size() ||
        value[pos + 2] != ':' || !readDigits(pos + 3, 2, minute) ||
        pos + 5 >= value.size() || value[pos + 5] != ':' ||
        !readDigits(pos + 6, 2, second)) {
        return false;
    }
    if (hour > 23 || minute > 59 || second > 59) {
        return false;
    }
    pos += 8;

    // Optional fractional seconds.
    if (pos < value.size() && value[pos] == '.') {
        ++pos;
        const std::size_t frac_start = pos;
        while (pos < value.size() && isDigit(value[pos])) {
            ++pos;
        }
        if (pos == frac_start) {
            return false;  // '.' without digits
        }
    }

    if (pos == value.size()) {
        return true;  // no timezone
    }

    // Timezone: 'Z' or +/-HH:MM.
    if (value[pos] == 'Z') {
        return pos + 1 == value.size();
    }
    if (value[pos] != '+' && value[pos] != '-') {
        return false;
    }
    ++pos;
    int tz_hour = 0;
    int tz_minute = 0;
    if (!readDigits(pos, 2, tz_hour) || pos + 2 >= value.size() ||
        value[pos + 2] != ':' || !readDigits(pos + 3, 2, tz_minute)) {
        return false;
    }
    if (tz_hour > 15 || tz_minute > 59) {
        return false;
    }
    return pos + 5 == value.size();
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
