#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <chrono>
#include <csignal>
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
        std::size_t pos = 0;
        const int parsed = std::stoi(value, &pos);
        // Reject trailing garbage (e.g. "30x") rather than silently accepting
        // the numeric prefix.
        if (pos != std::string(value).size()) {
            return fallback;
        }
        return parsed;
    } catch (const std::exception&) {
        return fallback;
    }
}

// True when `address` parses to a loopback address (127.0.0.0/8 or ::1).
bool isLoopbackAddress(const std::string& address) {
    boost::system::error_code ec;
    const boost::asio::ip::address addr =
        boost::asio::ip::make_address(address, ec);
    return !ec && addr.is_loopback();
}

// Parses a non-negative decimal integer, rejecting signs, empty input and
// trailing garbage. Returns false on any malformed value.
bool parseUnsigned(const std::string& text, unsigned long& out) {
    if (text.empty() || text[0] < '0' || text[0] > '9') {
        return false;
    }
    try {
        std::size_t pos = 0;
        const unsigned long value = std::stoul(text, &pos);
        if (pos != text.size()) {
            return false;
        }
        out = value;
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool constantTimeEquals(const std::string& provided,
                        const std::string& expected) {
    // Iterate a fixed number of times, equal to the length of the expected
    // secret, so the running time does not depend on the length of the
    // attacker-controlled input. A length mismatch is folded into the result
    // instead of returning early, so it does not reveal the secret's length.
    unsigned char diff =
        static_cast<unsigned char>(provided.size() == expected.size() ? 0 : 1);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const unsigned char ca =
            i < provided.size() ? static_cast<unsigned char>(provided[i]) : 0;
        const unsigned char cb = static_cast<unsigned char>(expected[i]);
        diff |= ca ^ cb;
    }
    return diff == 0;
}

bool authorized(const daemon_agent::HttpRequest& request,
                const std::string& token) {
    if (token.empty()) {
        return true;  // authentication disabled
    }
    return constantTimeEquals(request.authorization, "Bearer " + token);
}

daemon_agent::HttpResponse makeError(int status, const std::string& message) {
    daemon_agent::HttpResponse response;
    response.status = status;
    response.content_type = "application/json";
    response.body = daemon_agent::makeJsonErrorBody(message);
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

// Keeps only printable ASCII characters (0x20..0x7E) and caps the length, so a
// host identifier from an authenticated agent cannot inject control sequences,
// non-ASCII bytes (which would break TEXT/UTF-8 storage) or extra header lines.
std::string sanitizeHost(const std::string& value) {
    std::string out;
    out.reserve(value.size());
    for (unsigned char c : value) {
        if (c >= 0x20 && c <= 0x7E) {
            out += static_cast<char>(c);
        }
        if (out.size() >= 255) {
            break;
        }
    }
    return out;
}

std::string hostOf(const daemon_agent::HttpRequest& request) {
    const std::string agent_host = sanitizeHost(request.agent_host);
    if (!agent_host.empty()) {
        return agent_host;
    }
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
            unsigned long value = 0;
            if (!parseUnsigned(argv[++i], value) || value == 0 ||
                value > 65535) {
                std::cerr << "daemon-agent-server: invalid --port\n";
                return 1;
            }
            port = static_cast<unsigned short>(value);
        } else if (arg == "--db-connection" && i + 1 < argc) {
            db_connection = argv[++i];
        } else if (arg == "--tls-cert" && i + 1 < argc) {
            tls_cert = argv[++i];
        } else if (arg == "--tls-key" && i + 1 < argc) {
            tls_key = argv[++i];
        } else if (arg == "--max-body-bytes" && i + 1 < argc) {
            unsigned long value = 0;
            if (!parseUnsigned(argv[++i], value) || value == 0) {
                std::cerr << "daemon-agent-server: invalid --max-body-bytes\n";
                return 1;
            }
            limits.max_body_bytes = static_cast<std::size_t>(value);
        } else if (arg == "--timeout-seconds" && i + 1 < argc) {
            unsigned long value = 0;
            if (!parseUnsigned(argv[++i], value) || value == 0) {
                std::cerr << "daemon-agent-server: invalid --timeout-seconds\n";
                return 1;
            }
            limits.timeout = std::chrono::seconds(value);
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
        if (!isLoopbackAddress(address)) {
            std::cerr << "daemon-agent-server: refusing to start without "
                         "authentication on a non-loopback address; set "
                         "DAEMON_AGENT_TOKEN or bind to a loopback address\n";
            return 1;
        }
        std::cout << "daemon-agent-server: authentication disabled "
                     "(DAEMON_AGENT_TOKEN not set, loopback only)\n";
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

    try {
        if (!tls_cert.empty() && !tls_key.empty()) {
            ssl = std::make_unique<boost::asio::ssl::context>(
                boost::asio::ssl::context::tls_server);
            ssl->set_options(boost::asio::ssl::context::default_workarounds |
                             boost::asio::ssl::context::no_sslv2 |
                             boost::asio::ssl::context::no_sslv3 |
                             boost::asio::ssl::context::no_tlsv1 |
                             boost::asio::ssl::context::no_tlsv1_1);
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
    } catch (const std::exception& e) {
        std::cerr << "daemon-agent-server: cannot start listener: " << e.what()
                  << "\n";
        return 1;
    }

    // Stop the io_context on SIGINT/SIGTERM so the process shuts down cleanly
    // (in-flight work is allowed to finish before io.run() returns).
    boost::asio::signal_set signals(io, SIGINT, SIGTERM);
    signals.async_wait([&io](const boost::system::error_code&, int) {
        std::cout << "daemon-agent-server: shutting down\n";
        io.stop();
    });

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
                if (!metrics_store.purgeOlderThan(retention_days, purge_error)) {
                    std::cerr << "daemon-agent-server: metrics purge failed: "
                              << purge_error << "\n";
                }
                if (!log_store.purgeOlderThan(retention_days, purge_error)) {
                    std::cerr << "daemon-agent-server: logs purge failed: "
                              << purge_error << "\n";
                }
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
