#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "common/version.hpp"
#include "db/log_store.hpp"
#include "db/metrics_store.hpp"
#include "http/http_server.hpp"
#include "ingest/logs.hpp"
#include "ingest/snapshot.hpp"
#include "json/json.hpp"

namespace {

constexpr const char* kMetricsPath = "/api/v1/metrics";
constexpr const char* kLogsPath = "/api/v1/logs";

// Connection string without a password: the password is expected to come from
// the environment (PGPASSWORD or DAEMON_AGENT_DB).
constexpr const char* kDefaultDbConnection =
    "host=127.0.0.1 port=5432 dbname=metrics user=daemon_agent";

std::string envOrDefault(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    if (value != nullptr && *value != '\0') {
        return value;
    }
    return fallback;
}

int envIntOrDefault(const char* name, int fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') {
        return fallback;
    }
    try {
        return std::stoi(value);
    } catch (const std::exception&) {
        return fallback;
    }
}

bool constantTimeEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i]) ^
                static_cast<unsigned char>(b[i]);
    }
    return diff == 0;
}

bool authorized(const daemon_agent::HttpRequest& request,
                const std::string& token) {
    if (token.empty()) {
        return true;  // authentication disabled
    }
    return constantTimeEquals(request.authorization, "Bearer " + token) ||
           constantTimeEquals(request.authorization, token);
}

daemon_agent::HttpResponse makeError(int status, const std::string& message) {
    daemon_agent::HttpResponse response;
    response.status = status;
    response.content_type = "application/json";
    response.body = "{\"error\":\"" + message + "\"}";
    return response;
}

daemon_agent::HttpResponse makeAccepted(std::size_t count) {
    daemon_agent::HttpResponse response;
    response.status = 202;
    response.content_type = "application/json";
    response.body = "{\"status\":\"accepted\",\"stored\":" +
                    std::to_string(count) + "}";
    return response;
}

std::string hostOf(const daemon_agent::HttpRequest& request) {
    return request.remote_address.empty() ? "unknown" : request.remote_address;
}

daemon_agent::HttpResponse handleMetrics(
    daemon_agent::MetricsStore& store,
    const daemon_agent::HttpRequest& request) {
    daemon_agent::json::Value snapshot;
    std::string error;
    if (!daemon_agent::json::parse(request.body, snapshot, error)) {
        std::cerr << "daemon-agent-server: invalid metrics JSON: " << error
                  << "\n";
        return makeError(400, "invalid json");
    }

    std::vector<daemon_agent::MetricSample> samples;
    if (!daemon_agent::flattenSnapshot(snapshot, samples)) {
        return makeError(400, "invalid snapshot");
    }

    if (!store.insertSnapshot(hostOf(request), samples, error)) {
        std::cerr << "daemon-agent-server: metrics storage error: " << error
                  << "\n";
        return makeError(500, "storage failure");
    }

    std::cout << "metrics stored: " << samples.size() << " samples from "
              << hostOf(request) << "\n";
    return makeAccepted(samples.size());
}

daemon_agent::HttpResponse handleLogs(
    daemon_agent::LogStore& store,
    const daemon_agent::HttpRequest& request) {
    daemon_agent::json::Value document;
    std::string error;
    if (!daemon_agent::json::parse(request.body, document, error)) {
        std::cerr << "daemon-agent-server: invalid logs JSON: " << error << "\n";
        return makeError(400, "invalid json");
    }

    std::vector<daemon_agent::LogEntry> entries;
    if (!daemon_agent::parseLogEntries(document, entries, error)) {
        std::cerr << "daemon-agent-server: invalid log records: " << error
                  << "\n";
        return makeError(400, "invalid logs");
    }

    if (!store.insertLogs(hostOf(request), entries, error)) {
        std::cerr << "daemon-agent-server: logs storage error: " << error
                  << "\n";
        return makeError(500, "storage failure");
    }

    std::cout << "logs stored: " << entries.size() << " records from "
              << hostOf(request) << "\n";
    return makeAccepted(entries.size());
}

}  // namespace

int main(int argc, char** argv) {
    std::string address = "0.0.0.0";
    unsigned short port = 8080;
    std::string db_connection = envOrDefault("DAEMON_AGENT_DB",
                                             kDefaultDbConnection);
    std::string tls_cert;
    std::string tls_key;
    daemon_agent::HttpLimits limits;
    const int retention_days =
        envIntOrDefault("DAEMON_AGENT_RETENTION_DAYS", 30);

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--address" && i + 1 < argc) {
            address = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = static_cast<unsigned short>(std::stoi(argv[++i]));
        } else if (arg == "--db-connection" && i + 1 < argc) {
            db_connection = argv[++i];
        } else if (arg == "--tls-cert" && i + 1 < argc) {
            tls_cert = argv[++i];
        } else if (arg == "--tls-key" && i + 1 < argc) {
            tls_key = argv[++i];
        } else if (arg == "--max-body-bytes" && i + 1 < argc) {
            limits.max_body_bytes =
                static_cast<std::size_t>(std::stoull(argv[++i]));
        } else if (arg == "--timeout-seconds" && i + 1 < argc) {
            limits.timeout = std::chrono::seconds(std::stoi(argv[++i]));
        } else if (arg == "-h" || arg == "--help") {
            std::cout
                << "usage: daemon-agent-server [--address <addr>] "
                   "[--port <port>] [--db-connection <conninfo>] "
                   "[--tls-cert <pem>] [--tls-key <pem>] "
                   "[--max-body-bytes <n>] [--timeout-seconds <n>]\n";
            return 0;
        } else {
            std::cerr << "daemon-agent-server: unknown argument '" << arg
                      << "'\n";
            return 1;
        }
    }

    std::cout << "daemon-agent-server v" << daemon_agent::kVersionString
              << "\n";

    const std::string token = envOrDefault("DAEMON_AGENT_TOKEN", "");
    if (token.empty()) {
        std::cout << "daemon-agent-server: authentication disabled "
                     "(DAEMON_AGENT_TOKEN not set)\n";
    }

    std::string error;
    daemon_agent::MetricsStore metrics_store(db_connection);
    if (!metrics_store.connect(error)) {
        std::cerr << "daemon-agent-server: cannot connect to PostgreSQL: "
                  << error << "\n";
        return 1;
    }
    if (!metrics_store.ensureSchema(error)) {
        std::cerr << "daemon-agent-server: cannot prepare metrics schema: "
                  << error << "\n";
        return 1;
    }

    daemon_agent::LogStore log_store(db_connection);
    if (!log_store.connect(error)) {
        std::cerr << "daemon-agent-server: cannot connect to PostgreSQL: "
                  << error << "\n";
        return 1;
    }
    if (!log_store.ensureSchema(error)) {
        std::cerr << "daemon-agent-server: cannot prepare logs schema: "
                  << error << "\n";
        return 1;
    }

    auto handler = [&](const daemon_agent::HttpRequest& request) {
        if (!authorized(request, token)) {
            return makeError(401, "unauthorized");
        }
        if (request.path == kMetricsPath || request.path == kLogsPath) {
            if (request.method != "POST") {
                return makeError(405, "method not allowed");
            }
            if (request.path == kMetricsPath) {
                return handleMetrics(metrics_store, request);
            }
            return handleLogs(log_store, request);
        }
        return makeError(404, "not found");
    };

    boost::asio::io_context io;

    std::unique_ptr<boost::asio::ssl::context> ssl;
    std::unique_ptr<daemon_agent::HttpServer> http_server;
    std::unique_ptr<daemon_agent::HttpsServer> https_server;
    unsigned short bound_port = port;

    if (!tls_cert.empty() && !tls_key.empty()) {
        ssl = std::make_unique<boost::asio::ssl::context>(
            boost::asio::ssl::context::tls_server);
        ssl->set_options(boost::asio::ssl::context::default_workarounds |
                         boost::asio::ssl::context::no_sslv2 |
                         boost::asio::ssl::context::no_sslv3);
        ssl->use_certificate_chain_file(tls_cert);
        ssl->use_private_key_file(tls_key, boost::asio::ssl::context::pem);
        https_server = std::make_unique<daemon_agent::HttpsServer>(
            io, address, port, limits, *ssl, handler);
        https_server->start();
        bound_port = https_server->port();
        std::cout << "daemon-agent-server: TLS enabled\n";
    } else {
        http_server = std::make_unique<daemon_agent::HttpServer>(
            io, address, port, limits, handler);
        http_server->start();
        bound_port = http_server->port();
    }

    // Periodically purge data older than the retention window.
    if (retention_days > 0) {
        auto timer = std::make_shared<boost::asio::steady_timer>(io);
        auto tick = std::make_shared<std::function<void()>>();
        *tick = [&, timer]() {
            timer->expires_after(std::chrono::hours(1));
            timer->async_wait([&, tick](const boost::system::error_code& ec) {
                if (ec) {
                    return;
                }
                std::string purge_error;
                metrics_store.purgeOlderThan(retention_days, purge_error);
                log_store.purgeOlderThan(retention_days, purge_error);
                (*tick)();
            });
        };
        (*tick)();
        std::cout << "daemon-agent-server: retention " << retention_days
                  << " days\n";
    }

    std::cout << "listening on " << address << ":" << bound_port << "\n";

    // Serve connections on a small thread pool. The stores serialise their own
    // database access internally, so several threads may share them safely.
    unsigned int thread_count = std::thread::hardware_concurrency();
    if (thread_count == 0) {
        thread_count = 1;
    }
    std::vector<std::thread> pool;
    pool.reserve(thread_count - 1);
    for (unsigned int i = 1; i < thread_count; ++i) {
        pool.emplace_back([&io]() { io.run(); });
    }
    io.run();
    for (std::thread& worker : pool) {
        worker.join();
    }
    return 0;
}
