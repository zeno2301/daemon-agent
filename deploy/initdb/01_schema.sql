-- Time-series schema for infrastructure metrics and network logs.
-- Loaded automatically by the PostgreSQL container on first start
-- (mounted at /docker-entrypoint-initdb.d).

-- Raw metric samples (one row per metric value).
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

-- One-minute metric rollup maintained by the server on ingest.
CREATE TABLE IF NOT EXISTS metrics_rollup_1m (
    bucket       TIMESTAMPTZ      NOT NULL,
    host         TEXT             NOT NULL,
    metric       TEXT             NOT NULL,
    labels       JSONB            NOT NULL DEFAULT '{}'::jsonb,
    sample_count BIGINT           NOT NULL DEFAULT 0,
    value_sum    DOUBLE PRECISION NOT NULL DEFAULT 0,
    value_min    DOUBLE PRECISION NOT NULL,
    value_max    DOUBLE PRECISION NOT NULL,
    PRIMARY KEY (bucket, host, metric, labels)
);

-- Raw network log records.
CREATE TABLE IF NOT EXISTS network_logs (
    id          BIGSERIAL PRIMARY KEY,
    ts          TIMESTAMPTZ NOT NULL DEFAULT now(),
    host        TEXT        NOT NULL,
    log_time    TIMESTAMPTZ,
    level       TEXT,
    component   TEXT,
    source      TEXT,
    destination TEXT,
    status      TEXT,
    bytes       BIGINT      NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS network_logs_ts_idx
    ON network_logs (ts DESC);

CREATE INDEX IF NOT EXISTS network_logs_level_ts_idx
    ON network_logs (level, ts DESC);

-- One-minute network log rollup maintained by the server on ingest.
CREATE TABLE IF NOT EXISTS network_logs_rollup_1m (
    bucket      TIMESTAMPTZ NOT NULL,
    host        TEXT        NOT NULL,
    level       TEXT        NOT NULL,
    log_count   BIGINT      NOT NULL DEFAULT 0,
    total_bytes BIGINT      NOT NULL DEFAULT 0,
    PRIMARY KEY (bucket, host, level)
);
