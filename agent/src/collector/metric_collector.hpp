#pragma once

#include "collector/proc_reader.hpp"
#include "common/metrics.hpp"

namespace daemon_agent {

// Aggregates all metric sources into a single snapshot.
class MetricCollector {
public:
    // Reads every supported source once and returns the combined result.
    // Individual sources that fail to read are left at their default values.
    MetricsSnapshot collect() const;
};

}  // namespace daemon_agent
