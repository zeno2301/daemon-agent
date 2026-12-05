#include <exception>
#include <iostream>
#include <string>
#include <utility>

#include "app/daemon.hpp"
#include "common/version.hpp"

namespace {

void printUsage(const char* program) {
    std::cout << "usage: " << program << " [--config <path>]\n"
              << "  -c, --config <path>  path to a key = value config file\n"
              << "  -h, --help           show this help\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string config_path;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if ((arg == "-c" || arg == "--config") && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::cerr << "daemon-agent: unknown argument '" << arg << "'\n";
            printUsage(argv[0]);
            return 1;
        }
    }

    std::cout << "daemon-agent v" << daemon_agent::kVersionString << "\n";

    daemon_agent::AgentConfig config;
    if (!config_path.empty()) {
        std::string error;
        if (!daemon_agent::loadConfig(config_path, config, error)) {
            std::cerr << "daemon-agent: " << error << "\n";
            return 1;
        }
    }

    try {
        daemon_agent::Daemon daemon(std::move(config));
        return daemon.run();
    } catch (const std::exception& e) {
        std::cerr << "daemon-agent: fatal: " << e.what() << "\n";
        return 1;
    }
}
