-- Time-series schema for infrastructure metrics.
-- Loaded automatically by the PostgreSQL container on first start
-- (mounted at /docker-entrypoint-initdb.d).

CREATE TABLE IF NOT EXISTS metrics_samples (
    id     BIGSERIAL PRIMARY KEY,
    ts     TIMESTAMPTZ      NOT NULL DEFAULT now(),
    host   TEXT             NOT NULL,
    metric TEXT             NOT NULL,
    value  DOUBLE PRECISION NOT NULL,
    labels JSONB            NOT NULL DEFAULT '{}'::jsonb
);

CREATE INDEX IF NOT EXISTS metrics_samples_ts_idx
    ON metrics_samples (ts DESC);

CREATE INDEX IF NOT EXISTS metrics_samples_metric_ts_idx
    ON metrics_samples (metric, ts DESC);
