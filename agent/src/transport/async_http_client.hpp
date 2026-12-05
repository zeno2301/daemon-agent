#pragma once

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>

namespace daemon_agent {

// Minimal asynchronous HTTP/1.1 client built on Boost.Asio, templated on the
// stream type so it works over plain TCP and TLS.
//
// One instance performs a single request; create a new instance per request
// and keep it alive through a std::shared_ptr (the async chain holds itself
// alive via enable_shared_from_this).
template <typename Stream>
class AsyncHttpClientT
    : public std::enable_shared_from_this<AsyncHttpClientT<Stream>> {
public:
    using StreamType = Stream;

    struct Response {
        bool ok = false;  // transport-level success
        int status = 0;   // HTTP status code (0 if not parsed)
        std::string body;
    };

    using Handler = std::function<void(Response)>;

    // Largest response body the client will buffer.
    static constexpr std::size_t kMaxResponseBytes = 1024 * 1024;

    // Upper bound on the whole request (resolve, connect, handshake, write,
    // read). Prevents a hung or unresponsive server from leaving the request
    // pending forever and accumulating clients.
    static constexpr std::chrono::seconds kRequestTimeout{30};

    AsyncHttpClientT(boost::asio::io_context& io, Stream stream,
                     std::string host, std::string port);

    // Sends "POST <path>" with the given body. `handler` is invoked exactly
    // once, on the io_context thread, when the request completes or fails.
    // `authorization` (may be empty) is sent as the Authorization header.
    // `extra_headers` (may be empty) holds additional raw header lines, each
    // terminated by CRLF.
    void post(std::string path, std::string content_type, std::string body,
              std::string authorization, std::string extra_headers,
              Handler handler);

private:
    static constexpr bool kIsTls =
        std::is_same_v<Stream,
                       boost::asio::ssl::stream<boost::asio::ip::tcp::socket>>;

    void onResolve(const boost::system::error_code& ec,
                   boost::asio::ip::tcp::resolver::results_type results);
    void onConnect(const boost::system::error_code& ec);
    void writeRequest();
    void onWrite(const boost::system::error_code& ec, std::size_t bytes);
    void onReadStatus(const boost::system::error_code& ec, std::size_t bytes);
    void onReadBody(const boost::system::error_code& ec, std::size_t bytes);
    void onTimeout(const boost::system::error_code& ec);

    void finish(bool ok, int status, std::string body);
    static int parseStatusCode(const std::string& status_line);

    boost::asio::io_context& io_;
    boost::asio::ip::tcp::resolver resolver_;
    Stream stream_;
    boost::asio::steady_timer deadline_;
    boost::asio::streambuf response_buffer_;

    std::string host_;
    std::string port_;
    std::string request_;
    std::string status_line_;
    std::string body_;
    Handler handler_;
};

using AsyncHttpClient =
    AsyncHttpClientT<boost::asio::ip::tcp::socket>;
using AsyncHttpsClient =
    AsyncHttpClientT<boost::asio::ssl::stream<boost::asio::ip::tcp::socket>>;

}  // namespace daemon_agent
