#include "db/metrics_store.hpp"

#include <exception>
#include <utility>

namespace daemon_agent {

MetricsStore::MetricsStore(std::string connection_string)
    : connection_string_(std::move(connection_string)) {}

MetricsStore::~MetricsStore() = default;

bool MetricsStore::connect(std::string& error) {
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

bool MetricsStore::ensureSchema(std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connection_) {
        error = "not connected";
        return false;
    }
    try {
        pqxx::work txn(*connection_);
        txn.exec(
            "CREATE TABLE IF NOT EXISTS metrics_samples ("
            "  id     BIGSERIAL PRIMARY KEY,"
            "  ts     TIMESTAMPTZ      NOT NULL DEFAULT now(),"
            "  host   TEXT             NOT NULL,"
            "  metric TEXT             NOT NULL,"
            "  value  DOUBLE PRECISION NOT NULL,"
            "  labels JSONB            NOT NULL DEFAULT '{}'::jsonb"
            ")");
        txn.exec(
            "CREATE INDEX IF NOT EXISTS metrics_samples_ts_idx "
            "ON metrics_samples (ts DESC)");
        txn.exec(
            "CREATE INDEX IF NOT EXISTS metrics_samples_metric_ts_idx "
            "ON metrics_samples (metric, ts DESC)");
        txn.exec(
            "CREATE TABLE IF NOT EXISTS metrics_rollup_1m ("
            "  bucket       TIMESTAMPTZ      NOT NULL,"
            "  host         TEXT             NOT NULL,"
            "  metric       TEXT             NOT NULL,"
            "  labels       JSONB            NOT NULL DEFAULT '{}'::jsonb,"
            "  sample_count BIGINT           NOT NULL DEFAULT 0,"
            "  value_sum    DOUBLE PRECISION NOT NULL DEFAULT 0,"
            "  value_min    DOUBLE PRECISION NOT NULL,"
            "  value_max    DOUBLE PRECISION NOT NULL,"
            "  PRIMARY KEY (bucket, host, metric, labels)"
            ")");
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

bool MetricsStore::insertSnapshot(const std::string& host,
                                   const std::vector<MetricSample>& samples,
                                   std::string& error) {
    if (samples.empty()) {
        return true;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connection_) {
        error = "not connected";
        return false;
    }
    try {
        pqxx::work txn(*connection_);
        for (const MetricSample& sample : samples) {
            txn.exec_params(
                "INSERT INTO metrics_samples (host, metric, value, labels) "
                "VALUES ($1, $2, $3, $4::jsonb)",
                host, sample.metric, sample.value, sample.labels);

            // Maintain the one-minute rollup in the same transaction so the
            // aggregate never diverges from the raw samples.
            txn.exec_params(
                "INSERT INTO metrics_rollup_1m "
                "  (bucket, host, metric, labels, sample_count, value_sum, "
                "   value_min, value_max) "
                "VALUES (date_trunc('minute', now()), $1, $2, $3::jsonb, "
                "        1, $4, $4, $4) "
                "ON CONFLICT (bucket, host, metric, labels) DO UPDATE SET "
                "  sample_count = metrics_rollup_1m.sample_count + 1, "
                "  value_sum    = metrics_rollup_1m.value_sum + "
                "                 EXCLUDED.value_sum, "
                "  value_min    = LEAST(metrics_rollup_1m.value_min, "
                "                       EXCLUDED.value_min), "
                "  value_max    = GREATEST(metrics_rollup_1m.value_max, "
                "                          EXCLUDED.value_max)",
                host, sample.metric, sample.labels, sample.value);
        }
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

bool MetricsStore::purgeOlderThan(int days, std::string& error) {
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
            "DELETE FROM metrics_samples "
            "WHERE ts < now() - make_interval(days => $1)",
            days);
        txn.exec_params(
            "DELETE FROM metrics_rollup_1m "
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
