#pragma once

#include <vector>

#include "db/metrics_store.hpp"
#include "json/json.hpp"

namespace daemon_agent {

// Flattens a metrics snapshot JSON document (as produced by the agent's
// `common/metrics_json.hpp`) into a flat list of time-series samples.
//
// Scalar fields are expanded as `<prefix><field>`; per-core and per-interface
// values carry a label identifying the source. Non-numeric fields (such as an
// interface name) are ignored.
//
// Returns false when `snapshot` is not a JSON object.
bool flattenSnapshot(const json::Value& snapshot,
                     std::vector<MetricSample>& out);

}  // namespace daemon_agent
