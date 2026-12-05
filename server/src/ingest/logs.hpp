#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "db/log_store.hpp"
#include "json/json.hpp"

namespace daemon_agent {

// Upper bound on the number of log records accepted in a single request, so a
// hostile or misconfigured agent cannot exhaust the database with one call.
inline constexpr std::size_t kMaxLogEntriesPerRequest = 10000;

// Parses a JSON array of log objects into `out`.
//
// Returns false (and fills `error`) when the document is not a JSON array or
// contains an element that is not a JSON object.
bool parseLogEntries(const json::Value& document,
                     std::vector<LogEntry>& out,
                     std::string& error);

}  // namespace daemon_agent
