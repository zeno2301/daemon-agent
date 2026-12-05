#include "http/http_server.hpp"

#include <boost/asio/read.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/write.hpp>

#include <algorithm>
#include <cctype>
#include <istream>
#include <sstream>
#include <string>
#include <utility>

namespace daemon_agent {
namespace {

std::string statusText(int status) {
    switch (status) {
        case 200:
            return "OK";
        case 201:
            return "Created";
        case 202:
            return "Accepted";
        case 204:
            return "No Content";
        case 400:
            return "Bad Request";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 413:
            return "Payload Too Large";
        case 500:
            return "Internal Server Error";
        default:
            return "OK";
    }
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

}  // namespace

// ---- HttpServer ----

HttpServer::HttpServer(boost::asio::io_context& io, const std::string& address,
                       unsigned short port, RequestHandler handler)
    : acceptor_(io), handler_(std::move(handler)) {
    const boost::asio::ip::tcp::endpoint endpoint(
        boost::asio::ip::make_address(address), port);
    acceptor_.open(endpoint.protocol());
    acceptor_.set_option(boost::asio::ip::tcp::acceptor::reuse_address(true));
    acceptor_.bind(endpoint);
    acceptor_.listen();
}

void HttpServer::start() { doAccept(); }

unsigned short HttpServer::port() const {
    return acceptor_.local_endpoint().port();
}

void HttpServer::doAccept() {
    acceptor_.async_accept(
        [this](const boost::system::error_code& ec,
               boost::asio::ip::tcp::socket socket) {
            if (!ec) {
                std::make_shared<HttpConnection>(std::move(socket), handler_)
                    ->start();
            }
            if (acceptor_.is_open()) {
                doAccept();
            }
        });
}

// ---- HttpConnection ----

HttpConnection::HttpConnection(boost::asio::ip::tcp::socket socket,
                               HttpServer::RequestHandler handler)
    : socket_(std::move(socket)), handler_(std::move(handler)) {
    boost::system::error_code ec;
    const boost::asio::ip::tcp::endpoint endpoint =
        socket_.remote_endpoint(ec);
    if (!ec) {
        request_.remote_address = endpoint.address().to_string();
    }
}

void HttpConnection::start() { doReadHeaders(); }

void HttpConnection::doReadHeaders() {
    auto self = shared_from_this();
    boost::asio::async_read_until(
        socket_, buffer_, "\r\n\r\n",
        [self](const boost::system::error_code& ec, std::size_t bytes) {
            if (ec) {
                self->close();
                return;
            }
            std::istream stream(&self->buffer_);
            std::string headers;
            headers.resize(bytes);
            stream.read(&headers[0], static_cast<std::streamsize>(bytes));
            self->parseHeaders(headers);
            self->readBody(self->content_length_);
        });
}

void HttpConnection::parseHeaders(const std::string& headers) {
    // Request line: "<METHOD> <PATH> <VERSION>".
    const std::size_t line_end = headers.find("\r\n");
    const std::string request_line =
        headers.substr(0, line_end == std::string::npos ? headers.size()
                                                        : line_end);

    std::istringstream line_stream(request_line);
    std::string version;
    line_stream >> request_.method >> request_.path >> version;

    // Content-Length, matched case-insensitively.
    content_length_ = 0;
    const std::string lower = toLower(headers);
    const std::string key = "content-length:";
    std::size_t pos = lower.find(key);
    if (pos != std::string::npos) {
        pos += key.size();
        while (pos < headers.size() &&
               (headers[pos] == ' ' || headers[pos] == '	')) {
            ++pos;
        }
        while (pos < headers.size() && headers[pos] >= '0' &&
               headers[pos] <= '9') {
            content_length_ =
                content_length_ * 10 + static_cast<std::size_t>(headers[pos] - '0');
            ++pos;
        }
    }
}

void HttpConnection::readBody(std::size_t content_length) {
    const std::size_t buffered = buffer_.size();

    if (buffered >= content_length) {
        request_.body.resize(content_length);
        if (content_length > 0) {
            std::istream stream(&buffer_);
            stream.read(&request_.body[0],
                        static_cast<std::streamsize>(content_length));
        }
        handleRequest();
        return;
    }

    request_.body.resize(buffered);
    if (buffered > 0) {
        std::istream stream(&buffer_);
        stream.read(&request_.body[0], static_cast<std::streamsize>(buffered));
    }

    const std::size_t remaining = content_length - buffered;
    auto self = shared_from_this();
    boost::asio::async_read(
        socket_, buffer_, boost::asio::transfer_exactly(remaining),
        [self, remaining](const boost::system::error_code& ec, std::size_t) {
            if (ec) {
                self->close();
                return;
            }
            std::istream stream(&self->buffer_);
            std::string rest;
            rest.resize(remaining);
            stream.read(&rest[0], static_cast<std::streamsize>(remaining));
            self->request_.body += rest;
            self->handleRequest();
        });
}

void HttpConnection::handleRequest() {
    response_ = handler_(request_);
    buildResponse();

    auto self = shared_from_this();
    boost::asio::async_write(
        socket_, boost::asio::buffer(response_buffer_),
        [self](const boost::system::error_code&, std::size_t) { self->close(); });
}

void HttpConnection::buildResponse() {
    response_buffer_.clear();
    response_buffer_ += "HTTP/1.1 " + std::to_string(response_.status) + " " +
                        statusText(response_.status) + "\r\n";
    response_buffer_ += "Content-Type: " + response_.content_type + "\r\n";
    response_buffer_ +=
        "Content-Length: " + std::to_string(response_.body.size()) + "\r\n";
    response_buffer_ += "Connection: close\r\n\r\n";
    response_buffer_ += response_.body;
}

void HttpConnection::close() {
    boost::system::error_code ec;
    socket_.shutdown(boost::asio::ip::tcp::socket::shutdown_both, ec);
    socket_.close(ec);
}

}  // namespace daemon_agent
