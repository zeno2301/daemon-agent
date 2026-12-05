#pragma once

#include <string>

namespace daemon_agent {

// Runtime configuration of the agent, loaded from a "key = value" file.
struct AgentConfig {
    std::string server_host = "127.0.0.1";
    std::string server_port = "8080";
    std::string metrics_path = "/api/v1/metrics";
    int interval_seconds = 5;
};

// Loads configuration from `path`. Recognised keys:
//   server_host, server_port, metrics_path, interval_seconds.
// Unknown keys and invalid values are reported through `error`.
// Returns false on I/O failure or invalid content.
bool loadConfig(const std::string& path, AgentConfig& out, std::string& error);

}  // namespace daemon_agent
