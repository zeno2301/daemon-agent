#include <boost/asio.hpp>

#include <iostream>
#include <string>
#include <vector>

#include "common/version.hpp"
#include "db/metrics_store.hpp"
#include "http/http_server.hpp"
#include "ingest/snapshot.hpp"
#include "json/json.hpp"

namespace {

constexpr const char* kMetricsPath = "/api/v1/metrics";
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

daemon_agent::HttpResponse handleRequest(
    daemon_agent::MetricsStore& store,
    const daemon_agent::HttpRequest& request) {
    if (request.method != "POST" || request.path != kMetricsPath) {
        return makeError(404, "not found");
    }

    daemon_agent::json::Value snapshot;
    std::string error;
    if (!daemon_agent::json::parse(request.body, snapshot, error)) {
        std::cerr << "daemon-agent-server: invalid JSON: " << error << "\n";
        return makeError(400, "invalid json");
    }

    std::vector<daemon_agent::MetricSample> samples;
    if (!daemon_agent::flattenSnapshot(snapshot, samples)) {
        return makeError(400, "invalid snapshot");
    }

    if (!store.insertSnapshot(request.remote_address, samples, error)) {
        std::cerr << "daemon-agent-server: storage error: " << error << "\n";
        return makeError(500, "storage failure");
    }

    std::cout << "metrics stored: " << samples.size() << " samples from "
              << (request.remote_address.empty() ? "unknown"
                                                 : request.remote_address)
              << "\n";

    daemon_agent::HttpResponse response;
    response.status = 202;
    response.content_type = "application/json";
    response.body =
        "{\"status\":\"accepted\",\"samples\":" +
        std::to_string(samples.size()) + "}";
    return response;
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

    daemon_agent::MetricsStore store(db_connection);
    std::string error;
    if (!store.connect(error)) {
        std::cerr << "daemon-agent-server: cannot connect to PostgreSQL: "
                  << error << "\n";
        return 1;
    }
    if (!store.ensureSchema(error)) {
        std::cerr << "daemon-agent-server: cannot prepare schema: " << error
                  << "\n";
        return 1;
    }

    boost::asio::io_context io;
    daemon_agent::HttpServer server(
        io, address, port,
        [&store](const daemon_agent::HttpRequest& request) {
            return handleRequest(store, request);
        });
    server.start();

    std::cout << "listening on " << address << ":" << server.port() << "\n";
    io.run();
    return 0;
}
