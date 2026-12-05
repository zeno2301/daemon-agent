#include "config/config.hpp"

#include <fstream>
#include <stdexcept>
#include <string>

namespace daemon_agent {
namespace {

std::string trim(const std::string& s) {
    const std::size_t begin = s.find_first_not_of(" 	\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const std::size_t end = s.find_last_not_of(" 	\r\n");
    return s.substr(begin, end - begin + 1);
}

}  // namespace

bool loadConfig(const std::string& path, AgentConfig& out, std::string& error) {
    std::ifstream file(path);
    if (!file.is_open()) {
        error = "cannot open config file: " + path;
        return false;
    }

    std::string line;
    int line_number = 0;
    while (std::getline(file, line)) {
        ++line_number;
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }

        const std::size_t sep = trimmed.find('=');
        if (sep == std::string::npos) {
            error = "line " + std::to_string(line_number) +
                    ": expected 'key = value'";
            return false;
        }

        const std::string key = trim(trimmed.substr(0, sep));
        const std::string value = trim(trimmed.substr(sep + 1));

        if (key == "server_host") {
            out.server_host = value;
        } else if (key == "server_port") {
            try {
                std::size_t pos = 0;
                const int port = std::stoi(value, &pos);
                if (pos != value.size() || port <= 0 || port > 65535) {
                    throw std::out_of_range("invalid port");
                }
                out.server_port = value;
            } catch (const std::exception&) {
                error = "line " + std::to_string(line_number) +
                        ": server_port must be an integer in 1..65535";
                return false;
            }
        } else if (key == "metrics_path") {
            if (value.empty() || value[0] != '/') {
                error = "line " + std::to_string(line_number) +
                        ": metrics_path must start with '/'";
                return false;
            }
            out.metrics_path = value;
        } else if (key == "logs_path") {
            if (value.empty() || value[0] != '/') {
                error = "line " + std::to_string(line_number) +
                        ": logs_path must start with '/'";
                return false;
            }
            out.logs_path = value;
        } else if (key == "log_path") {
            out.log_path = value;
        } else if (key == "host_id") {
            out.host_id = value;
        } else if (key == "auth_token") {
            out.auth_token = value;
        } else if (key == "tls") {
            if (value == "true" || value == "1" || value == "yes") {
                out.tls = true;
            } else if (value == "false" || value == "0" || value == "no") {
                out.tls = false;
            } else {
                error = "line " + std::to_string(line_number) +
                        ": tls must be true or false";
                return false;
            }
        } else if (key == "tls_ca") {
            out.tls_ca = value;
        } else if (key == "interval_seconds") {
            try {
                std::size_t pos = 0;
                const int interval = std::stoi(value, &pos);
                if (pos != value.size() || interval <= 0) {
                    throw std::out_of_range("invalid interval");
                }
                out.interval_seconds = interval;
            } catch (const std::exception&) {
                error = "line " + std::to_string(line_number) +
                        ": interval_seconds must be a positive integer";
                return false;
            }
        } else {
            error = "line " + std::to_string(line_number) + ": unknown key '" +
                    key + "'";
            return false;
        }
    }

    return true;
}

}  // namespace daemon_agent
