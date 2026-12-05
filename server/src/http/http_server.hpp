#pragma once

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "http/http_types.hpp"

namespace daemon_agent {

// Resource limits and timeouts applied to every connection. They protect the
// server against oversized requests and slow clients (slowloris).
struct HttpLimits {
    std::size_t max_header_bytes = 16 * 1024;
    std::size_t max_body_bytes = 1024 * 1024;
    std::size_t max_connections = 1024;
    std::chrono::seconds timeout{30};
};

using RequestHandler = std::function<HttpResponse(const HttpRequest&)>;

// One client connection. Templated on the stream type so the same logic serves
// both plain TCP and TLS (ssl::stream) connections. Internal to the servers.
template <typename Stream>
class HttpConnectionT
    : public std::enable_shared_from_this<HttpConnectionT<Stream>> {
public:
    HttpConnectionT(Stream stream, std::string remote_address,
                    HttpLimits limits, RequestHandler handler,
                    std::function<void()> on_close = {});

    void start();

private:
    void armTimer();
    void onTimeout(const boost::system::error_code& ec);
    void readHeaderChunk();
    void parseHeaders(const std::string& headers);
    void readBody(std::size_t content_length);
    void handleRequest();
    void buildResponse();
    void writeAndClose();
    void sendErrorAndClose(int status, const std::string& message);
    void close();

    Stream stream_;
    boost::asio::steady_timer timer_;
    std::array<char, 4096> chunk_{};
    std::string header_buffer_;
    std::string body_buffer_;
    HttpRequest request_;
    HttpResponse response_;
    std::string response_buffer_;
    std::size_t content_length_ = 0;
    HttpLimits limits_;
    RequestHandler handler_;
    std::function<void()> on_close_;
    bool closed_ = false;
    bool reject_request_ = false;
};

using TcpStream = boost::asio::ip::tcp::socket;
using TlsStream = boost::asio::ssl::stream<boost::asio::ip::tcp::socket>;

// Plain HTTP/1.1 server.
class HttpServer {
public:
    HttpServer(boost::asio::io_context& io, const std::string& address,
               unsigned short port, HttpLimits limits, RequestHandler handler);

    void start();

    // Actual bound port (useful when constructed with port 0).
    unsigned short port() const;

private:
    void doAccept();

    boost::asio::ip::tcp::acceptor acceptor_;
    HttpLimits limits_;
    RequestHandler handler_;
    std::shared_ptr<std::atomic<std::size_t>> connection_count_;
    std::size_t max_connections_ = 0;
};

// HTTPS/1.1 server. Uses the supplied SSL context (certificate and key).
class HttpsServer {
public:
    HttpsServer(boost::asio::io_context& io, const std::string& address,
                unsigned short port, HttpLimits limits,
                boost::asio::ssl::context& ssl, RequestHandler handler);

    void start();

    unsigned short port() const;

private:
    void doAccept();

    boost::asio::ip::tcp::acceptor acceptor_;
    boost::asio::ssl::context& ssl_;
    HttpLimits limits_;
    RequestHandler handler_;
    std::shared_ptr<std::atomic<std::size_t>> connection_count_;
    std::size_t max_connections_ = 0;
};

}  // namespace daemon_agent
