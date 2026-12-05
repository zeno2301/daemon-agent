#include "app/daemon.hpp"

#include <csignal>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

#include "common/metrics_json.hpp"
#include "transport/async_http_client.hpp"

namespace daemon_agent {

Daemon::Daemon(AgentConfig config)
    : config_(std::move(config)),
      io_(),
      signals_(io_, SIGINT, SIGTERM),
      timer_(io_) {}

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

}  // namespace daemon_agent
