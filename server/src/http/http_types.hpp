#pragma once

#include <string>
#include <string_view>

#include "common/json_escape.hpp"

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

// Builds a JSON error body of the form {"error":"<message>"}, escaping the
// message so arbitrary text cannot break the JSON document. Shared by the
// request handler and the connection layer to keep the format in one place.
inline std::string makeJsonErrorBody(std::string_view message) {
    std::string body;
    body.reserve(message.size() + 16);
    body += "{\"error\":";
    detail::appendJsonString(body, message);
    body += '}';
    return body;
}

}  // namespace daemon_agent
