#pragma once

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <string>

#include "collector/log_tailer.hpp"
#include "collector/metric_collector.hpp"
#include "common/metrics.hpp"
#include "config/config.hpp"

namespace daemon_agent {

// The agent's main loop: periodically collects system metrics and network log
// records, serialises them and sends them to the central server over HTTP(S).
// Runs on a single io_context thread until a termination signal arrives.
class Daemon {
public:
    explicit Daemon(AgentConfig config);

    // Blocks until SIGINT/SIGTERM. Returns the process exit code.
    int run();

private:
    void scheduleTick();
    void onTick();
    void sendSnapshot(const MetricsSnapshot& snapshot);
    void collectAndSendLogs();
    void sendJson(const std::string& path, std::string body,
                  const std::string& label);

    AgentConfig config_;
    boost::asio::io_context io_;
    boost::asio::ssl::context ssl_ctx_{boost::asio::ssl::context::tls_client};
    boost::asio::signal_set signals_;
    boost::asio::steady_timer timer_;
    MetricCollector collector_;
    LogTailer log_tailer_;
};

}  // namespace daemon_agent
