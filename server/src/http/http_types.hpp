#pragma once

#include <string>

namespace daemon_agent {

// A minimal HTTP request: we only care about the method, path and body.
struct HttpRequest {
    std::string method;
    std::string path;
    std::string body;
};

// A minimal HTTP response.
struct HttpResponse {
    int status = 200;
    std::string content_type = "text/plain";
    std::string body;
};

}  // namespace daemon_agent
