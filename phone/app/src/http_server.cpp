// SPDX-License-Identifier: GPL-3.0-or-later
#include "http_server.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <utility>

#include "sonora/phone/http_request.h"

namespace sonora::phone {

namespace {

// A phone on Wi-Fi sends its whole request at once; one that has not in
// this long is a stuck or hostile peer.
constexpr uint64_t kRequestTimeoutNs = 5'000'000'000;
// A listener whose socket took nothing for this long has gone.
constexpr uint64_t kStallTimeoutNs = 5'000'000'000;
// What the kernel may hold for a phone that is not reading (it doubles this):
// audio queued there is delay nobody can take back.
constexpr int kStreamSendBuffer = 32 * 1024;
constexpr const char* kNewAddress = "NEW-ADDRESS\n";

// Small blocks must leave as they are made, not wait for the last one's ACK.
void low_delay(int fd) {
    const int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    ::setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &kStreamSendBuffer, sizeof kStreamSendBuffer);
}

std::string bare(int status) {
    HttpResponse r;
    r.status = status;
    return response_head(r);
}

}  // namespace

HttpServer::HttpServer(Config config, PhoneService& service, PcmFanout& fanout)
    : config_(config), service_(service), fanout_(fanout) {}

HttpServer::~HttpServer() {
    for (Connection& c : connections_) close(c);
    if (listen_fd_ >= 0) ::close(listen_fd_);
}

bool HttpServer::open(std::string& error) {
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listen_fd_ < 0) {
        error = std::string("cannot open a network socket: ") + std::strerror(errno);
        return false;
    }
    // A switch-off and on again must find the port free, not in TIME_WAIT.
    const int one = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(config_.port);
    a.sin_addr.s_addr = htonl(config_.address);
    if (::bind(listen_fd_, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
        error = errno == EADDRINUSE
                    ? "port " + std::to_string(config_.port) + " is in use by another program"
                    : std::string("cannot use the network address: ") + std::strerror(errno);
        return false;
    }
    if (::listen(listen_fd_, kMaxConnections) != 0) {
        error = std::string("cannot listen: ") + std::strerror(errno);
        return false;
    }
    return true;
}

void HttpServer::accept_one(uint64_t now_ns) {
    sockaddr_in peer{};
    socklen_t len = sizeof peer;
    const int fd = ::accept4(listen_fd_, reinterpret_cast<sockaddr*>(&peer), &len, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) return;
    const bool ours = peer.sin_family == AF_INET && in_subnet(ntohl(peer.sin_addr.s_addr), config_.peers);
    if (!ours || static_cast<int>(connections_.size()) >= kMaxConnections) {
        ::close(fd);
        return;
    }
    Connection c;
    c.fd = fd;
    c.opened_ns = c.progress_ns = now_ns;
    connections_.push_back(std::move(c));
}

void HttpServer::read_from(Connection& c, uint64_t now_ns) {
    char buf[1024];
    const ssize_t n = ::recv(c.fd, buf, sizeof buf, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        close(c);
        return;
    }
    if (n < 0) return;
    if (c.answered) return;   // a stream's peer has nothing more to say
    c.in.append(buf, static_cast<std::size_t>(n));
    c.progress_ns = now_ns;
    answer(c, now_ns);
}

void HttpServer::answer(Connection& c, uint64_t now_ns) {
    HttpRequest req;
    const ParseResult p = parse_request(c.in, req);
    if (p == ParseResult::Incomplete) return;
    c.answered = true;
    c.in.clear();
    if (p != ParseResult::Complete) {
        c.out = bare(404);
        return;
    }
    const HttpResponse r = service_.handle(req, now_ns);
    if (!r.stream) {
        c.out = response_head(r) + r.body;
        return;
    }
    c.listener = fanout_.add();
    if (c.listener >= 0) low_delay(c.fd);
    c.out = c.listener >= 0 ? response_head(r) : bare(503);
}

void HttpServer::write_to(Connection& c, uint64_t now_ns) {
    if (c.listener >= 0 && c.out.empty()) fanout_.next(c.listener, c.out);
    if (c.out.empty()) return;
    const ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
    if (n < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) close(c);
        return;
    }
    c.out.erase(0, static_cast<std::size_t>(n));
    c.progress_ns = now_ns;
    // One answer per connection: once it is out, the connection ends.
    if (c.out.empty() && c.answered && c.listener < 0) close(c);
}

bool HttpServer::expired(const Connection& c, uint64_t now_ns) const {
    if (!c.answered) return now_ns - c.opened_ns > kRequestTimeoutNs;
    return !c.out.empty() && now_ns - c.progress_ns > kStallTimeoutNs;
}

void HttpServer::close(Connection& c) {
    if (c.fd < 0) return;
    ::close(c.fd);
    c.fd = -1;
    if (c.listener >= 0) fanout_.remove(c.listener);
    c.listener = -1;
}

bool HttpServer::take_new_address() {
    if (commands_.find(kNewAddress) == std::string::npos) return false;
    commands_.clear();
    return true;
}

void HttpServer::drop_all() {
    for (Connection& c : connections_) close(c);
    connections_.clear();
}

bool HttpServer::turn(int wait_ms, int stdin_fd, uint64_t now_ns) {
    std::vector<pollfd> fds;
    fds.push_back({stdin_fd, POLLIN, 0});
    const bool room = static_cast<int>(connections_.size()) < kMaxConnections;
    fds.push_back({room ? listen_fd_ : -1, POLLIN, 0});
    for (Connection& c : connections_) {
        if (c.listener >= 0 && c.out.empty()) fanout_.next(c.listener, c.out);
        short events = POLLIN;
        if (!c.out.empty()) events |= POLLOUT;
        fds.push_back({c.fd, events, 0});
    }
    const int ready = ::poll(fds.data(), fds.size(), wait_ms);
    if (ready < 0 && errno != EINTR) return false;
    if (ready > 0 && (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
        char sink[256];
        const ssize_t n = ::read(stdin_fd, sink, sizeof sink);
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) return false;
        if (n > 0) commands_.append(sink, static_cast<std::size_t>(n));
        if (commands_.size() > sizeof sink) commands_.erase(0, commands_.size() - sizeof sink);
    }
    if (ready > 0 && (fds[1].revents & POLLIN) != 0) accept_one(now_ns);
    // fds[2 + i] belongs to connections_[i]: accept_one appended past them.
    for (std::size_t i = 0; i + 2 < fds.size(); ++i) {
        Connection& c = connections_[i];
        const short ev = fds[i + 2].revents;
        if ((ev & (POLLERR | POLLNVAL)) != 0) close(c);
        if (c.fd >= 0 && (ev & (POLLIN | POLLHUP)) != 0) read_from(c, now_ns);
        if (c.fd >= 0 && (ev & POLLOUT) != 0) write_to(c, now_ns);
        if (c.fd >= 0 && expired(c, now_ns)) close(c);
    }
    connections_.erase(std::remove_if(connections_.begin(), connections_.end(),
                                      [](const Connection& c) { return c.fd < 0; }),
                       connections_.end());
    return true;
}

}  // namespace sonora::phone
