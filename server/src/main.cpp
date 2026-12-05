#include <boost/asio.hpp>

#include <iostream>
#include <string>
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
constexpr const char* kDefaultDbConnection =
    "host=127.0.0.1 port=5432 dbname=metrics user=daemon_agent "
    "password=daemon_agent";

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
        std::cerr << "daemon-agent-server: invalid logs JSON: " << error
                  << "\n";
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

daemon_agent::HttpResponse handleRequest(
    daemon_agent::MetricsStore& metrics_store,
    daemon_agent::LogStore& log_store,
    const daemon_agent::HttpRequest& request) {
    if (request.method != "POST") {
        return makeError(404, "not found");
    }
    if (request.path == kMetricsPath) {
        return handleMetrics(metrics_store, request);
    }
    if (request.path == kLogsPath) {
        return handleLogs(log_store, request);
    }
    return makeError(404, "not found");
}

}  // namespace

int main(int argc, char** argv) {
    std::string address = "0.0.0.0";
    unsigned short port = 8080;
    std::string db_connection = kDefaultDbConnection;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--address" && i + 1 < argc) {
            address = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = static_cast<unsigned short>(std::stoi(argv[++i]));
        } else if (arg == "--db-connection" && i + 1 < argc) {
            db_connection = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "usage: daemon-agent-server [--address <addr>] "
                         "[--port <port>] [--db-connection <conninfo>]\n";
            return 0;
        } else {
            std::cerr << "daemon-agent-server: unknown argument '" << arg
                      << "'\n";
            return 1;
        }
    }

    std::cout << "daemon-agent-server v" << daemon_agent::kVersionString
              << "\n";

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

    boost::asio::io_context io;
    daemon_agent::HttpServer server(
        io, address, port,
        [&metrics_store, &log_store](const daemon_agent::HttpRequest& request) {
            return handleRequest(metrics_store, log_store, request);
        });
    server.start();

    std::cout << "listening on " << address << ":" << server.port() << "\n";
    io.run();
    return 0;
}
