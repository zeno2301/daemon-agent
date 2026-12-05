#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <pqxx/pqxx>

namespace daemon_agent {

// A single time-series sample: one metric value with its label set.
struct MetricSample {
    std::string metric;
    double value = 0.0;
    std::string labels = "{}";  // JSON object text, e.g. {"core":"0"}
};

// Persists metric samples into a PostgreSQL time-series table and maintains a
// one-minute rollup. Thread-safe: the single libpqxx connection is guarded by a
// mutex, so several io_context threads may share one store.
//
// The connection string follows the libpq format, e.g.
//   "host=127.0.0.1 port=5432 dbname=metrics user=daemon_agent password=..."
// All methods report failures through `error` instead of throwing.
class MetricsStore {
public:
    explicit MetricsStore(std::string connection_string);
    ~MetricsStore();

    MetricsStore(const MetricsStore&) = delete;
    MetricsStore& operator=(const MetricsStore&) = delete;

    // Opens the connection. Returns false (and fills `error`) on failure.
    bool connect(std::string& error);

    // Creates the time-series table and indexes if they do not exist yet.
    bool ensureSchema(std::string& error);

    // Inserts all `samples` for `host` inside a single transaction.
    bool insertSnapshot(const std::string& host,
                        const std::vector<MetricSample>& samples,
                        std::string& error);

    // Deletes samples and rollups older than `days` days.
    bool purgeOlderThan(int days, std::string& error);

private:
    std::string connection_string_;
    std::unique_ptr<pqxx::connection> connection_;
    std::mutex mutex_;
};

}  // namespace daemon_agent
