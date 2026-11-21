// SPDX-License-Identifier: GPL-3.0-or-later
#include "socket_transport.h"

#include "http_wire.h"

#ifdef SONORA_ASSISTANT_TLS
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>

#include <cerrno>
#include <chrono>
#endif

namespace sonora::assistant {

#ifdef SONORA_ASSISTANT_TLS

bool tls_available() noexcept { return true; }

namespace {

using Clock = std::chrono::steady_clock;

int remaining(Clock::time_point deadline) {
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
    return ms.count() < 0 ? 0 : static_cast<int>(ms.count());
}

enum class Wait { Ready, Timeout, Error };

Wait wait_fd(int fd, short ev, Clock::time_point deadline) {
    pollfd p{fd, ev, 0};
    for (;;) {
        int r = ::poll(&p, 1, remaining(deadline));
        if (r > 0) return Wait::Ready;
        if (r == 0) return Wait::Timeout;
        if (errno != EINTR) return Wait::Error;
    }
}

// One TLS connection, every operation bounded by the deadline. There is no
// plain-socket path: what is not TLS-verified is never written to.
class Conn {
public:
    explicit Conn(const TransportConfig& cfg) : cfg_(cfg) {}
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;
    ~Conn() {
        if (ssl_) SSL_free(ssl_);
        if (ctx_) SSL_CTX_free(ctx_);
        if (fd_ >= 0) ::close(fd_);
    }

    TransportStatus open(const Url& u, Clock::time_point deadline, std::string& why) {
        addrinfo hints{};
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* res = nullptr;
        if (::getaddrinfo(u.host.c_str(), u.port.c_str(), &hints, &res) != 0 || !res)
            return TransportStatus::Offline;
        TransportStatus st = TransportStatus::Offline;
        for (addrinfo* a = res; a; a = a->ai_next) {
            st = connect_one(a, deadline);
            if (st == TransportStatus::Ok || st == TransportStatus::Timeout) break;
        }
        ::freeaddrinfo(res);
        if (st != TransportStatus::Ok) return st;
        return handshake(u.host, deadline, why);
    }

    TransportStatus send_all(const std::string& d, Clock::time_point deadline) {
        std::size_t off = 0;
        while (off < d.size()) {
            int r = SSL_write(ssl_, d.data() + off, static_cast<int>(d.size() - off));
            if (r > 0) {
                off += static_cast<std::size_t>(r);
                continue;
            }
            Wait w = want(r, deadline);
            if (w == Wait::Timeout) return TransportStatus::Timeout;
            if (w == Wait::Error) return TransportStatus::Failed;
        }
        return TransportStatus::Ok;
    }

    TransportStatus read_all(std::string& out, Clock::time_point deadline) {
        char buf[4096];
        for (;;) {
            int r = SSL_read(ssl_, buf, sizeof buf);
            if (r > 0) {
                out.append(buf, static_cast<std::size_t>(r));
                if (out.size() > kMaxResponseBytes) return TransportStatus::Failed;
                if (response_complete(out)) return TransportStatus::Ok;
                continue;
            }
            const int e = SSL_get_error(ssl_, r);
            // Connection: close was asked for; a server that closes without
            // close_notify after a whole response still gave a whole response.
            if (e == SSL_ERROR_ZERO_RETURN || e == SSL_ERROR_SYSCALL || e == SSL_ERROR_SSL)
                return response_complete(out, true) ? TransportStatus::Ok
                                                    : TransportStatus::Failed;
            Wait w = want(r, deadline);
            if (w == Wait::Timeout) return TransportStatus::Timeout;
            if (w == Wait::Error) return TransportStatus::Failed;
        }
    }

private:
    TransportStatus reset(TransportStatus s) {
        ::close(fd_);
        fd_ = -1;
        return s;
    }

    TransportStatus connect_one(addrinfo* a, Clock::time_point deadline) {
        fd_ = ::socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (fd_ < 0) return TransportStatus::Failed;
        ::fcntl(fd_, F_SETFL, ::fcntl(fd_, F_GETFL, 0) | O_NONBLOCK);
        if (::connect(fd_, a->ai_addr, a->ai_addrlen) == 0) return TransportStatus::Ok;
        if (errno != EINPROGRESS) return reset(TransportStatus::Offline);
        Wait w = wait_fd(fd_, POLLOUT, deadline);
        if (w == Wait::Timeout) return reset(TransportStatus::Timeout);
        int err = 0;
        socklen_t l = sizeof err;
        if (w == Wait::Error || ::getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &l) != 0 || err != 0)
            return reset(TransportStatus::Offline);
        return TransportStatus::Ok;
    }

    Wait want(int r, Clock::time_point deadline) {
        int e = SSL_get_error(ssl_, r);
        if (e == SSL_ERROR_WANT_READ) return wait_fd(fd_, POLLIN, deadline);
        if (e == SSL_ERROR_WANT_WRITE) return wait_fd(fd_, POLLOUT, deadline);
        return Wait::Error;
    }

    bool load_trust() {
        if (cfg_.ca_file.empty()) return SSL_CTX_set_default_verify_paths(ctx_) == 1;
        return SSL_CTX_load_verify_locations(ctx_, cfg_.ca_file.c_str(), nullptr) == 1;
    }

    TransportStatus handshake(const std::string& host, Clock::time_point deadline,
                              std::string& why) {
        ctx_ = SSL_CTX_new(TLS_client_method());
        if (!ctx_) return TransportStatus::Failed;
        SSL_CTX_set_min_proto_version(ctx_, TLS1_2_VERSION);
        if (!load_trust()) {
            why = "no CA certificates to verify against";
            return TransportStatus::Failed;
        }
        // Verification is unconditional (ADR-0307 §6): a peer whose chain
        // or name does not check out fails the handshake itself.
        SSL_CTX_set_verify(ctx_, SSL_VERIFY_PEER, nullptr);
        ssl_ = SSL_new(ctx_);
        if (!ssl_ || SSL_set_fd(ssl_, fd_) != 1) return TransportStatus::Failed;
        SSL_set_tlsext_host_name(ssl_, host.c_str());
        if (SSL_set1_host(ssl_, host.c_str()) != 1) return TransportStatus::Failed;
        for (;;) {
            int r = SSL_connect(ssl_);
            if (r == 1) break;
            Wait w = want(r, deadline);
            if (w == Wait::Timeout) return TransportStatus::Timeout;
            if (w == Wait::Error) {
                long v = SSL_get_verify_result(ssl_);
                why = v != X509_V_OK ? std::string("certificate refused: ") +
                                           X509_verify_cert_error_string(v)
                                     : "TLS handshake failed";
                return TransportStatus::Failed;
            }
        }
        // Belt and braces: never write to a peer that is not verified.
        if (SSL_get_verify_result(ssl_) != X509_V_OK || !SSL_get0_peer_certificate(ssl_)) {
            why = "certificate refused";
            return TransportStatus::Failed;
        }
        return TransportStatus::Ok;
    }

    const TransportConfig& cfg_;
    int fd_ = -1;
    SSL_CTX* ctx_ = nullptr;
    SSL* ssl_ = nullptr;
};

}  // namespace

TransportStatus SocketTransport::post(const Request& request, const std::string& key,
                                      Response& out) {
    out = Response{};
    auto say = [&](const std::string& m) {
        if (cfg_.log) cfg_.log(m);
    };
    Url u;
    if (!parse_https_url(cfg_.url, u)) {
        say("assistant: refused endpoint (https only)");
        return out.status = TransportStatus::Failed;
    }
    if (!header_safe(key)) {
        say("assistant: refused a key with control characters");
        return out.status = TransportStatus::Failed;
    }
    const auto deadline = Clock::now() + std::chrono::milliseconds(cfg_.timeout_ms);
    Conn c(cfg_);
    std::string why;
    TransportStatus st = c.open(u, deadline, why);
    if (st == TransportStatus::Ok) {
        std::string wire = request_head(u, cfg_.headers, cfg_.key_header, key,
                                        request.body.size());
        wire += request.body;
        st = c.send_all(wire, deadline);
        wire.assign(wire.size(), '\0');
    }
    std::string raw;
    if (st == TransportStatus::Ok) st = c.read_all(raw, deadline);
    if (st == TransportStatus::Ok && !split_response(raw, out)) st = TransportStatus::Failed;
    // Size and outcome only: neither the body nor the key is ever logged.
    say("assistant: POST " + u.host + " status " + std::to_string(static_cast<int>(st)) +
        " http " + std::to_string(out.http_status) + " sent " +
        std::to_string(request.body.size()) + " bytes" + (why.empty() ? "" : ": " + why));
    return out.status = st;
}

#else  // no TLS in this build

bool tls_available() noexcept { return false; }

TransportStatus SocketTransport::post(const Request&, const std::string&, Response& out) {
    // Checked before any socket exists: without TLS the key would go out in
    // clear, so nothing goes out at all and the operator is told why.
    out = Response{};
    if (cfg_.log) cfg_.log("assistant: this build has no TLS; nothing sent");
    return out.status = TransportStatus::NoTls;
}

#endif

}  // namespace sonora::assistant
