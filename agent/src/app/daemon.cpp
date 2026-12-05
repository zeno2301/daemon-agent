#include "app/daemon.hpp"

#include <csignal>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/log_json.hpp"
#include "common/log_parser.hpp"
#include "common/metrics_json.hpp"
#include "transport/async_http_client.hpp"

namespace daemon_agent {

Daemon::Daemon(AgentConfig config)
    : config_(std::move(config)),
      io_(),
      signals_(io_, SIGINT, SIGTERM),
      timer_(io_),
      log_tailer_(config_.log_path) {}

int Daemon::run() {
    signals_.async_wait([this](const boost::system::error_code& ec, int signum) {
        if (!ec) {
            std::cout << "daemon-agent: received signal " << signum
                      << ", shutting down\n";
            io_.stop();
        }
    });

    std::cout << "daemon-agent: sending to " << config_.server_host << ":"
              << config_.server_port << config_.metrics_path << " every "
              << config_.interval_seconds << "s\n";
    if (!config_.log_path.empty()) {
        std::cout << "daemon-agent: tailing logs from " << config_.log_path
                  << " -> " << config_.logs_path << "\n";
    }

    scheduleTick();
    io_.run();
    return 0;
}

void Daemon::scheduleTick() {
    timer_.expires_after(std::chrono::seconds(config_.interval_seconds));
    timer_.async_wait([this](const boost::system::error_code& ec) {
        if (!ec) {
            onTick();
        }
    });
}

void Daemon::onTick() {
    const MetricsSnapshot snapshot = collector_.collect();
    sendSnapshot(snapshot);
    collectAndSendLogs();
    scheduleTick();
}

void Daemon::sendSnapshot(const MetricsSnapshot& snapshot) {
    std::string body = toJson(snapshot);

    auto client = std::make_shared<AsyncHttpClient>(io_, config_.server_host,
                                                    config_.server_port);
    client->post(config_.metrics_path, "application/json", std::move(body),
                 [client](AsyncHttpClient::Response response) {
                     if (response.ok && response.status >= 200 &&
                         response.status < 300) {
                         std::cout << "daemon-agent: metrics sent (HTTP "
                                   << response.status << ")\n";
                     } else {
                         std::cerr << "daemon-agent: send failed (ok="
                                   << response.ok
                                   << ", status=" << response.status << ")\n";
                     }
                 });
}

void Daemon::collectAndSendLogs() {
    if (config_.log_path.empty()) {
        return;
    }

    std::string buffer;
    std::string error;
    if (!log_tailer_.readNew(buffer, error)) {
        std::cerr << "daemon-agent: " << error << "\n";
        return;
    }
    if (buffer.empty()) {
        return;
    }

    LogParser parser;
    std::vector<LogRecord> records;
    parser.parse(buffer, records);
    if (records.empty()) {
        return;
    }
    sendLogs(toJsonArray(records));
}

void Daemon::sendLogs(const std::string& body) {
    auto client = std::make_shared<AsyncHttpClient>(io_, config_.server_host,
                                                    config_.server_port);
    client->post(config_.logs_path, "application/json", body,
                 [client](AsyncHttpClient::Response response) {
                     if (response.ok && response.status >= 200 &&
                         response.status < 300) {
                         std::cout << "daemon-agent: logs sent (HTTP "
                                   << response.status << ")\n";
                     } else {
                         std::cerr << "daemon-agent: log send failed (ok="
                                   << response.ok
                                   << ", status=" << response.status << ")\n";
                     }
                 });
}

}  // namespace daemon_agent
