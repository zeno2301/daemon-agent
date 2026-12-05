#include "db/metrics_store.hpp"

#include <exception>
#include <utility>

namespace daemon_agent {

MetricsStore::MetricsStore(std::string connection_string)
    : connection_string_(std::move(connection_string)) {}

MetricsStore::~MetricsStore() = default;

bool MetricsStore::connect(std::string& error) {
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
    if (!connection_) {
        error = "not connected";
        return false;
    }
    if (samples.empty()) {
        return true;
    }
    try {
        pqxx::work txn(*connection_);
        for (const MetricSample& sample : samples) {
            txn.exec_params(
                "INSERT INTO metrics_samples (host, metric, value, labels) "
                "VALUES ($1, $2, $3, $4::jsonb)",
                host, sample.metric, sample.value, sample.labels);
        }
        txn.commit();
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

}  // namespace daemon_agent
