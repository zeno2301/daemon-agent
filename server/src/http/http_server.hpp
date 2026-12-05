#pragma once

#include <boost/asio.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "http/http_types.hpp"

namespace daemon_agent {

// Asynchronous, single-threaded HTTP/1.1 server built on Boost.Asio.
//
// Each connection handles exactly one request and then closes (the server
// advertises "Connection: close"), which keeps the implementation simple and
// is sufficient for an ingest endpoint.
class HttpServer {
public:
    using RequestHandler = std::function<HttpResponse(const HttpRequest&)>;

    HttpServer(boost::asio::io_context& io, const std::string& address,
               unsigned short port, RequestHandler handler);

    void start();

    // Actual bound port (useful when constructed with port 0).
    unsigned short port() const;

private:
    void doAccept();

    boost::asio::ip::tcp::acceptor acceptor_;
    RequestHandler handler_;
};

// One client connection. Internal to the server.
class HttpConnection : public std::enable_shared_from_this<HttpConnection> {
public:
    HttpConnection(boost::asio::ip::tcp::socket socket,
                   HttpServer::RequestHandler handler);

    void start();

private:
    void doReadHeaders();
    void parseHeaders(const std::string& headers);
    void readBody(std::size_t content_length);
    void handleRequest();
    void buildResponse();
    void close();

    boost::asio::ip::tcp::socket socket_;
    boost::asio::streambuf buffer_;
    HttpRequest request_;
    HttpResponse response_;
    std::string response_buffer_;
    std::size_t content_length_ = 0;
    HttpServer::RequestHandler handler_;
};

}  // namespace daemon_agent
