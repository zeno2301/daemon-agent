#pragma once

#include <boost/asio.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace daemon_agent {

// Minimal asynchronous HTTP/1.1 client built on Boost.Asio.
//
// One instance performs a single request; create a new instance per request
// and keep it alive through a std::shared_ptr (the async chain holds itself
// alive via enable_shared_from_this).
class AsyncHttpClient : public std::enable_shared_from_this<AsyncHttpClient> {
public:
    struct Response {
        bool ok = false;      // transport-level success
        int status = 0;       // HTTP status code (0 if not parsed)
        std::string body;
    };

    using Handler = std::function<void(Response)>;

    AsyncHttpClient(boost::asio::io_context& io, std::string host,
                    std::string port);

    // Sends "POST <path>" with the given body. `handler` is invoked exactly
    // once, on the io_context thread, when the request completes or fails.
    void post(std::string path, std::string content_type, std::string body,
              Handler handler);

private:
    void onResolve(const boost::system::error_code& ec,
                   boost::asio::ip::tcp::resolver::results_type results);
    void onConnect(const boost::system::error_code& ec);
    void onWrite(const boost::system::error_code& ec, std::size_t bytes);
    void onReadStatus(const boost::system::error_code& ec, std::size_t bytes);
    void onReadBody(const boost::system::error_code& ec, std::size_t bytes);

    void finish(bool ok, int status, std::string body);
    static int parseStatusCode(const std::string& status_line);

    boost::asio::io_context& io_;
    boost::asio::ip::tcp::resolver resolver_;
    boost::asio::ip::tcp::socket socket_;
    boost::asio::streambuf response_buffer_;

    std::string host_;
    std::string port_;
    std::string request_;
    std::string status_line_;
    Handler handler_;
};

}  // namespace daemon_agent
