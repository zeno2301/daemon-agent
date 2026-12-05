#pragma once

#include <string>
#include <vector>

#include "db/log_store.hpp"
#include "json/json.hpp"

namespace daemon_agent {

// Parses a JSON array of log objects into `out`.
//
// Returns false (and fills `error`) when the document is not a JSON array or
// contains an element that is not a JSON object.
bool parseLogEntries(const json::Value& document,
                     std::vector<LogEntry>& out,
                     std::string& error);

}  // namespace daemon_agent
