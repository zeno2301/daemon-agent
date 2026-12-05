#include "transport/async_http_client.hpp"

#include <boost/asio/connect.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/write.hpp>

#include <istream>
#include <iterator>
#include <utility>

namespace daemon_agent {

AsyncHttpClient::AsyncHttpClient(boost::asio::io_context& io, std::string host,
                                 std::string port)
    : io_(io),
      resolver_(io),
      socket_(io),
      host_(std::move(host)),
      port_(std::move(port)) {}

void AsyncHttpClient::post(std::string path, std::string content_type,
                           std::string body, Handler handler) {
    handler_ = std::move(handler);

    request_.clear();
    request_ += "POST ";
    request_ += path;
    request_ += " HTTP/1.1\r\n";
    request_ += "Host: " + host_ + ":" + port_ + "\r\n";
    request_ += "Content-Type: " + content_type + "\r\n";
    request_ += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    request_ += "Connection: close\r\n\r\n";
    request_ += body;

    auto self = shared_from_this();
    resolver_.async_resolve(
        host_, port_,
        [self](const boost::system::error_code& ec,
               boost::asio::ip::tcp::resolver::results_type results) {
            self->onResolve(ec, std::move(results));
        });
}

void AsyncHttpClient::onResolve(
    const boost::system::error_code& ec,
    boost::asio::ip::tcp::resolver::results_type results) {
    if (ec) {
        finish(false, 0, {});
        return;
    }
    auto self = shared_from_this();
    boost::asio::async_connect(
        socket_, results,
        [self](const boost::system::error_code& connect_ec,
               const boost::asio::ip::tcp::endpoint&) {
            self->onConnect(connect_ec);
        });
}

void AsyncHttpClient::onConnect(const boost::system::error_code& ec) {
    if (ec) {
        finish(false, 0, {});
        return;
    }
    auto self = shared_from_this();
    boost::asio::async_write(
        socket_, boost::asio::buffer(request_),
        [self](const boost::system::error_code& write_ec, std::size_t bytes) {
            self->onWrite(write_ec, bytes);
        });
}

void AsyncHttpClient::onWrite(const boost::system::error_code& ec,
                              std::size_t /*bytes*/) {
    if (ec) {
        finish(false, 0, {});
        return;
    }
    auto self = shared_from_this();
    boost::asio::async_read_until(
        socket_, response_buffer_, "\r\n",
        [self](const boost::system::error_code& read_ec, std::size_t bytes) {
            self->onReadStatus(read_ec, bytes);
        });
}

void AsyncHttpClient::onReadStatus(const boost::system::error_code& ec,
                                   std::size_t /*bytes*/) {
    if (ec) {
        finish(false, 0, {});
        return;
    }

    std::istream stream(&response_buffer_);
    std::getline(stream, status_line_);
    if (!status_line_.empty() && status_line_.back() == '\r') {
        status_line_.pop_back();
    }

    // The server closes the connection (Connection: close), so read to EOF.
    auto self = shared_from_this();
    boost::asio::async_read(
        socket_, response_buffer_, boost::asio::transfer_all(),
        [self](const boost::system::error_code& read_ec, std::size_t bytes) {
            self->onReadBody(read_ec, bytes);
        });
}

void AsyncHttpClient::onReadBody(const boost::system::error_code& ec,
                                 std::size_t /*bytes*/) {
    const bool ok = !ec || ec == boost::asio::error::eof;

    std::istream stream(&response_buffer_);
    std::string body{std::istreambuf_iterator<char>(stream),
                     std::istreambuf_iterator<char>()};

    finish(ok, parseStatusCode(status_line_), std::move(body));
}

void AsyncHttpClient::finish(bool ok, int status, std::string body) {
    if (!handler_) {
        return;
    }
    Handler handler = std::move(handler_);
    handler_ = nullptr;
    handler(Response{ok, status, std::move(body)});
}

int AsyncHttpClient::parseStatusCode(const std::string& status_line) {
    std::size_t space = status_line.find(' ');
    if (space == std::string::npos) {
        return 0;
    }
    int code = 0;
    for (std::size_t i = space + 1;
         i < status_line.size() && status_line[i] >= '0' &&
         status_line[i] <= '9';
         ++i) {
        code = code * 10 + (status_line[i] - '0');
    }
    return code;
}

}  // namespace daemon_agent
