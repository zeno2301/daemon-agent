#include <boost/asio.hpp>

#include <iostream>
#include <string>

#include "common/version.hpp"
#include "http/http_server.hpp"

namespace {

constexpr const char* kMetricsPath = "/api/v1/metrics";

daemon_agent::HttpResponse handleRequest(const daemon_agent::HttpRequest& request) {
    daemon_agent::HttpResponse response;

    if (request.method != "POST" || request.path != kMetricsPath) {
        response.status = 404;
        response.content_type = "application/json";
        response.body = "{\"error\":\"not found\"}";
        return response;
    }

    std::cout << "metrics received: " << request.body.size() << " bytes\n";
    response.status = 202;
    response.content_type = "application/json";
    response.body = "{\"status\":\"accepted\"}";
    return response;
}

}  // namespace

int main(int argc, char** argv) {
    std::string address = "0.0.0.0";
    unsigned short port = 8080;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--address" && i + 1 < argc) {
            address = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = static_cast<unsigned short>(std::stoi(argv[++i]));
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "usage: daemon-agent-server [--address <addr>] "
                         "[--port <port>]\n";
            return 0;
        } else {
            std::cerr << "daemon-agent-server: unknown argument '" << arg
                      << "'\n";
            return 1;
        }
    }

    std::cout << "daemon-agent-server v" << daemon_agent::kVersionString
              << "\n";

    boost::asio::io_context io;
    daemon_agent::HttpServer server(io, address, port, handleRequest);
    server.start();

    std::cout << "listening on " << address << ":" << server.port() << "\n";
    io.run();
    return 0;
}
