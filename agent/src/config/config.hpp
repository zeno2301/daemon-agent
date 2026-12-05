#pragma once

#include <string>

namespace daemon_agent {

// Runtime configuration of the agent, loaded from a "key = value" file.
struct AgentConfig {
    std::string server_host = "127.0.0.1";
    std::string server_port = "8080";
    std::string metrics_path = "/api/v1/metrics";
    std::string logs_path = "/api/v1/logs";
    int interval_seconds = 5;

    // Path to the network log file to tail. Empty disables log collection.
    std::string log_path;

    // Stable identifier reported to the server as the host name. When empty,
    // the system host name is used.
    std::string host_id;

    // Optional shared token sent as an Authorization: Bearer header.
    std::string auth_token;

    // Use TLS for the connection to the server.
    bool tls = false;
    // PEM file with the CA certificate used to verify the server. When empty,
    // the system trust store is used; the server certificate chain and its host
    // name are always verified.
    std::string tls_ca;
};

// Loads configuration from `path`. Recognised keys:
//   server_host, server_port, metrics_path, logs_path, interval_seconds,
//   log_path, host_id, auth_token, tls, tls_ca.
// Unknown keys and invalid values are reported through `error`.
// Returns false on I/O failure or invalid content.
bool loadConfig(const std::string& path, AgentConfig& out, std::string& error);

}  // namespace daemon_agent
