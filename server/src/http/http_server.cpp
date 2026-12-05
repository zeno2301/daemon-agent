#include "http/http_server.hpp"

#include <boost/asio/read.hpp>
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
        case 401:
            return "Unauthorized";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 408:
            return "Request Timeout";
        case 413:
            return "Payload Too Large";
        case 431:
            return "Request Header Fields Too Large";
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

std::string trim(const std::string& s) {
    const std::size_t begin = s.find_first_not_of(" 	");
    if (begin == std::string::npos) {
        return {};
    }
    const std::size_t end = s.find_last_not_of(" 	");
    return s.substr(begin, end - begin + 1);
}

}  // namespace

// ---- HttpConnectionT ----

template <typename Stream>
HttpConnectionT<Stream>::HttpConnectionT(Stream stream,
                                         std::string remote_address,
                                         HttpLimits limits,
                                         RequestHandler handler,
                                         std::function<void()> on_close)
    : stream_(std::move(stream)),
      timer_(stream_.get_executor()),
      limits_(limits),
      handler_(std::move(handler)),
      on_close_(std::move(on_close)) {
    request_.remote_address = std::move(remote_address);
}

template <typename Stream>
void HttpConnectionT<Stream>::start() {
    readHeaderChunk();
}

template <typename Stream>
void HttpConnectionT<Stream>::armTimer() {
    timer_.expires_after(limits_.timeout);
    auto self = this->shared_from_this();
    timer_.async_wait([self](const boost::system::error_code& ec) {
        self->onTimeout(ec);
    });
}

template <typename Stream>
void HttpConnectionT<Stream>::onTimeout(const boost::system::error_code& ec) {
    if (ec == boost::asio::error::operation_aborted) {
        return;  // cancelled because an operation completed in time
    }
    close();
}

template <typename Stream>
void HttpConnectionT<Stream>::readHeaderChunk() {
    armTimer();
    auto self = this->shared_from_this();
    stream_.async_read_some(
        boost::asio::buffer(chunk_),
        [self](const boost::system::error_code& ec, std::size_t bytes) {
            if (ec) {
                self->close();
                return;
            }
            self->header_buffer_.append(self->chunk_.data(), bytes);
            if (self->header_buffer_.size() > self->limits_.max_header_bytes) {
                self->sendErrorAndClose(431,
                                        "request header fields too large");
                return;
            }
            const std::size_t end = self->header_buffer_.find("\r\n\r\n");
            if (end == std::string::npos) {
                self->readHeaderChunk();
                return;
            }
            std::string headers = self->header_buffer_.substr(0, end + 4);
            self->body_buffer_ = self->header_buffer_.substr(end + 4);
            self->header_buffer_.clear();
            self->parseHeaders(headers);
            if (self->reject_request_) {
                self->sendErrorAndClose(400, "bad request");
                return;
            }
            self->readBody(self->content_length_);
        });
}

template <typename Stream>
void HttpConnectionT<Stream>::parseHeaders(const std::string& headers) {
    // Request line: "<METHOD> <PATH> <VERSION>".
    const std::size_t line_end = headers.find("\r\n");
    const std::string request_line =
        headers.substr(0, line_end == std::string::npos ? headers.size()
                                                        : line_end);
    std::istringstream line_stream(request_line);
    std::string version;
    line_stream >> request_.method >> request_.path >> version;

    // Drop any query string so routing only compares the path component.
    const std::size_t query = request_.path.find('?');
    if (query != std::string::npos) {
        request_.path.resize(query);
    }

    content_length_ = 0;
    bool length_overflow = false;
    bool seen_content_length = false;

    std::size_t pos =
        (line_end == std::string::npos) ? headers.size() : line_end + 2;
    while (pos < headers.size()) {
        std::size_t eol = headers.find("\r\n", pos);
        if (eol == std::string::npos) {
            eol = headers.size();
        }
        const std::string line = headers.substr(pos, eol - pos);
        pos = eol + 2;

        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const std::string name = toLower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));

        if (name == "content-length") {
            if (seen_content_length) {
                reject_request_ = true;  // conflicting duplicate header
                continue;
            }
            seen_content_length = true;
            std::size_t length = 0;
            for (char c : value) {
                if (c < '0' || c > '9') {
                    length_overflow = true;
                    break;
                }
                const std::size_t next =
                    length * 10 + static_cast<std::size_t>(c - '0');
                if (next < length) {  // wrapped around
                    length_overflow = true;
                    break;
                }
                length = next;
            }
            content_length_ = length;
        } else if (name == "transfer-encoding") {
            // Chunked bodies are not supported: refuse rather than mis-parse.
            reject_request_ = true;
        } else if (name == "authorization") {
            request_.authorization = value;
        } else if (name == "x-daemon-agent-host") {
            request_.agent_host = value;
        }
    }

    // An unparsable Content-Length is treated as an oversized body so the
    // connection is rejected rather than read indefinitely.
    if (length_overflow) {
        content_length_ = limits_.max_body_bytes + 1;
    }
}

template <typename Stream>
void HttpConnectionT<Stream>::readBody(std::size_t content_length) {
    if (content_length > limits_.max_body_bytes) {
        sendErrorAndClose(413, "payload too large");
        return;
    }

    if (body_buffer_.size() >= content_length) {
        request_.body.assign(body_buffer_.data(), content_length);
        body_buffer_.clear();
        handleRequest();
        return;
    }

    request_.body = std::move(body_buffer_);
    body_buffer_.clear();

    const std::size_t remaining = content_length - request_.body.size();
    armTimer();
    auto self = this->shared_from_this();
    boost::asio::async_read(
        stream_,
        boost::asio::dynamic_buffer(request_.body, limits_.max_body_bytes),
        boost::asio::transfer_exactly(remaining),
        [self](const boost::system::error_code& ec, std::size_t) {
            if (ec) {
                self->close();
                return;
            }
            self->handleRequest();
        });
}

template <typename Stream>
void HttpConnectionT<Stream>::handleRequest() {
    response_ = handler_(request_);
    buildResponse();
    writeAndClose();
}

template <typename Stream>
void HttpConnectionT<Stream>::buildResponse() {
    response_buffer_.clear();
    response_buffer_ += "HTTP/1.1 " + std::to_string(response_.status) + " " +
                        statusText(response_.status) + "\r\n";
    response_buffer_ += "Content-Type: " + response_.content_type + "\r\n";
    response_buffer_ +=
        "Content-Length: " + std::to_string(response_.body.size()) + "\r\n";
    response_buffer_ += "Connection: close\r\n\r\n";
    response_buffer_ += response_.body;
}

template <typename Stream>
void HttpConnectionT<Stream>::writeAndClose() {
    armTimer();
    auto self = this->shared_from_this();
    boost::asio::async_write(
        stream_, boost::asio::buffer(response_buffer_),
        [self](const boost::system::error_code&, std::size_t) {
            self->close();
        });
}

template <typename Stream>
void HttpConnectionT<Stream>::sendErrorAndClose(int status,
                                                const std::string& message) {
    response_.status = status;
    response_.content_type = "application/json";
    response_.body = "{\"error\":\"" + message + "\"}";
    buildResponse();
    writeAndClose();
}

template <typename Stream>
void HttpConnectionT<Stream>::close() {
    if (closed_) {
        return;
    }
    closed_ = true;
    boost::system::error_code ec;
    timer_.cancel(ec);
    stream_.lowest_layer().shutdown(
        boost::asio::ip::tcp::socket::shutdown_both, ec);
    stream_.lowest_layer().close(ec);
    if (on_close_) {
        on_close_();
    }
}

template class HttpConnectionT<TcpStream>;
template class HttpConnectionT<TlsStream>;

// ---- HttpServer ----

HttpServer::HttpServer(boost::asio::io_context& io, const std::string& address,
                       unsigned short port, HttpLimits limits,
                       RequestHandler handler)
    : acceptor_(io),
      limits_(limits),
      handler_(std::move(handler)),
      connection_count_(std::make_shared<std::atomic<std::size_t>>(0)),
      max_connections_(limits.max_connections) {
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
        [this](const boost::system::error_code& ec, TcpStream socket) {
            if (!ec) {
                if (connection_count_->load() >= max_connections_) {
                    // At capacity: drop the connection without serving it.
                    boost::system::error_code close_ec;
                    socket.close(close_ec);
                } else {
                    std::string remote;
                    boost::system::error_code ep_ec;
                    const boost::asio::ip::tcp::endpoint endpoint =
                        socket.remote_endpoint(ep_ec);
                    if (!ep_ec) {
                        remote = endpoint.address().to_string();
                    }
                    connection_count_->fetch_add(1);
                    std::shared_ptr<std::atomic<std::size_t>> counter =
                        connection_count_;
                    std::make_shared<HttpConnectionT<TcpStream>>(
                        std::move(socket), std::move(remote), limits_, handler_,
                        [counter]() { counter->fetch_sub(1); })
                        ->start();
                }
            }
            if (acceptor_.is_open()) {
                doAccept();
            }
        });
}

// ---- HttpsServer ----

HttpsServer::HttpsServer(boost::asio::io_context& io,
                         const std::string& address, unsigned short port,
                         HttpLimits limits, boost::asio::ssl::context& ssl,
                         RequestHandler handler)
    : acceptor_(io),
      ssl_(ssl),
      limits_(limits),
      handler_(std::move(handler)),
      connection_count_(std::make_shared<std::atomic<std::size_t>>(0)),
      max_connections_(limits.max_connections) {
    const boost::asio::ip::tcp::endpoint endpoint(
        boost::asio::ip::make_address(address), port);
    acceptor_.open(endpoint.protocol());
    acceptor_.set_option(boost::asio::ip::tcp::acceptor::reuse_address(true));
    acceptor_.bind(endpoint);
    acceptor_.listen();
}

void HttpsServer::start() { doAccept(); }

unsigned short HttpsServer::port() const {
    return acceptor_.local_endpoint().port();
}

void HttpsServer::doAccept() {
    acceptor_.async_accept(
        [this](const boost::system::error_code& ec, TcpStream socket) {
            if (!ec) {
                if (connection_count_->load() >= max_connections_) {
                    // At capacity: drop the connection without a handshake.
                    boost::system::error_code close_ec;
                    socket.close(close_ec);
                } else {
                    std::string remote;
                    boost::system::error_code ep_ec;
                    const boost::asio::ip::tcp::endpoint endpoint =
                        socket.remote_endpoint(ep_ec);
                    if (!ep_ec) {
                        remote = endpoint.address().to_string();
                    }

                    auto tls =
                        std::make_shared<TlsStream>(std::move(socket), ssl_);
                    connection_count_->fetch_add(1);
                    std::shared_ptr<std::atomic<std::size_t>> counter =
                        connection_count_;

                    // Bound the TLS handshake so a client that connects but
                    // never completes it cannot hold a connection slot open.
                    auto handshake_timer =
                        std::make_shared<boost::asio::steady_timer>(
                            tls->get_executor());
                    handshake_timer->expires_after(limits_.timeout);
                    handshake_timer->async_wait(
                        [tls](const boost::system::error_code& timer_ec) {
                            if (!timer_ec) {
                                // Timed out: closing the socket aborts the
                                // pending handshake, which then releases the
                                // connection slot.
                                boost::system::error_code close_ec;
                                tls->lowest_layer().close(close_ec);
                            }
                        });

                    tls->async_handshake(
                        boost::asio::ssl::stream_base::server,
                        [this, tls, remote = std::move(remote), counter,
                         handshake_timer](
                            const boost::system::error_code& hs_ec) mutable {
                            boost::system::error_code cancel_ec;
                            handshake_timer->cancel(cancel_ec);
                            if (!hs_ec) {
                                std::make_shared<HttpConnectionT<TlsStream>>(
                                    std::move(*tls), std::move(remote), limits_,
                                    handler_,
                                    [counter]() { counter->fetch_sub(1); })
                                    ->start();
                            } else {
                                counter->fetch_sub(1);
                            }
                        });
                }
            }
            if (acceptor_.is_open()) {
                doAccept();
            }
        });
}

}  // namespace daemon_agent
