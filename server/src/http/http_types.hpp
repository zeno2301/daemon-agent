#pragma once

#include <string>

namespace daemon_agent {

// A minimal HTTP request: we only care about the method, path and body.
struct HttpRequest {
    std::string method;
    std::string path;
    std::string body;
    std::string remote_address;   // peer IP, used to identify the reporting host
    std::string authorization;    // value of the Authorization header, if any
    std::string agent_host;       // optional agent-supplied host identifier
};

// A minimal HTTP response.
struct HttpResponse {
    int status = 200;
    std::string content_type = "text/plain";
    std::string body;
};

}  // namespace daemon_agent
