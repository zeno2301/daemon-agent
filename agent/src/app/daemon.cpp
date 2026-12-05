#include "app/daemon.hpp"

#include <csignal>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <boost/asio/ssl/host_name_verification.hpp>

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
      log_tailer_(config_.log_path) {
    if (config_.tls) {
        namespace ssl = boost::asio::ssl;
        ssl_ctx_.set_options(ssl::context::default_workarounds |
                             ssl::context::no_sslv2 |
                             ssl::context::no_sslv3 |
                             ssl::context::no_tlsv1 |
                             ssl::context::no_tlsv1_1);
        // Always verify both the server certificate chain and its host name.
        // When no explicit CA is configured, fall back to the system trust
        // store instead of silently disabling verification.
        if (!config_.tls_ca.empty()) {
            ssl_ctx_.load_verify_file(config_.tls_ca);
        } else {
            ssl_ctx_.set_default_verify_paths();
        }
        ssl_ctx_.set_verify_mode(ssl::verify_peer);
        ssl_ctx_.set_verify_callback(
            ssl::host_name_verification(config_.server_host));
    }
}

int Daemon::run() {
    signals_.async_wait([this](const boost::system::error_code& ec, int signum) {
        if (!ec) {
            std::cout << "daemon-agent: received signal " << signum
                      << ", shutting down\n";
            io_.stop();
        }
    });

    std::cout << "daemon-agent: sending to "
              << (config_.tls ? "https://" : "http://") << config_.server_host
              << ":" << config_.server_port << config_.metrics_path << " every "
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
    sendJson(config_.metrics_path, toJson(snapshot), "metrics");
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
    sendJson(config_.logs_path, toJsonArray(records), "logs");
}

void Daemon::sendJson(const std::string& path, std::string body,
                      const std::string& label) {
    auto onResponse = [label](auto response) {
        if (response.ok && response.status >= 200 && response.status < 300) {
            std::cout << "daemon-agent: " << label << " sent (HTTP "
                      << response.status << ")\n";
        } else {
            std::cerr << "daemon-agent: " << label << " send failed (ok="
                      << response.ok << ", status=" << response.status << ")\n";
        }
    };

    // The token is sent as a Bearer credential, matching the server's scheme.
    const std::string authorization =
        config_.auth_token.empty() ? std::string()
                                   : "Bearer " + config_.auth_token;

    if (config_.tls) {
        AsyncHttpsClient::StreamType stream(io_, ssl_ctx_);
        auto client = std::make_shared<AsyncHttpsClient>(
            io_, std::move(stream), config_.server_host, config_.server_port);
        client->post(path, "application/json", std::move(body), authorization,
                     onResponse);
    } else {
        auto client = std::make_shared<AsyncHttpClient>(
            io_, boost::asio::ip::tcp::socket(io_), config_.server_host,
            config_.server_port);
        client->post(path, "application/json", std::move(body), authorization,
                     onResponse);
    }
}

}  // namespace daemon_agent
