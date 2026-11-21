// SPDX-License-Identifier: GPL-3.0-or-later
// Loopback tests of the real TLS transport (ADR-0155 §6, ADR-0307 §6):
// a self-signed server must be refused before a byte of the request goes
// out, a trusted one gets the key as a header only, http is never spoken.
// Nothing leaves 127.0.0.1.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "../src/net/socket_transport.h"
#include "tls_test_server.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

using namespace sonora::assistant;

namespace {

const std::string kKey = "sk-test-SECRET-1234567890";
const char* const kReply = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\npong";

std::string tmp(const char* what) {
    return "/tmp/sonora_net_test_" + std::to_string(::getpid()) + "_" + what;
}

TransportConfig config(const std::string& url, std::string& logs, int timeout_ms = 3000) {
    TransportConfig c;
    c.url = url;
    c.timeout_ms = timeout_ms;
    c.log = [&logs](const std::string& m) { logs += m + "\n"; };
    return c;
}

// A plain TCP listener that accepts and stays silent until destroyed.
struct Silent {
    int fd = -1, port = 0;
    std::atomic<bool> accepted{false}, stop{false};
    std::thread th;
    Silent() {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
        socklen_t l = sizeof a;
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
        port = ntohs(a.sin_port);
        ::listen(fd, 1);
        th = std::thread([this] {
            int c = ::accept(fd, nullptr, nullptr);
            if (c < 0) return;
            accepted = true;
            while (!stop) ::usleep(1000);
            ::close(c);
        });
    }
    ~Silent() {
        stop = true;
        ::shutdown(fd, SHUT_RDWR);
        ::close(fd);
        if (th.joinable()) th.join();
    }
};

void self_signed_is_refused_before_sending(std::string& logs) {
    tls_test::SelfSigned id("localhost", tmp("selfsigned.pem"));
    tls_test::Server s(id, kReply);
    // No ca_file: the system CA bundle, exactly what the product uses.
    SocketTransport t(config(s.url("localhost"), logs));
    Response r;
    CHECK(t.post(Request{"{\"a\":1}"}, kKey, r) == TransportStatus::Failed);
    CHECK(r.http_status == 0 && r.body.empty());
    CHECK(!s.handshake_ok);
    CHECK(s.seen.empty());   // not one byte of the request, so not the key
    CHECK(logs.find("certificate refused") != std::string::npos);
}

void trusted_server_gets_key_as_header_only(std::string& logs) {
    tls_test::SelfSigned id("localhost", tmp("trusted.pem"));
    tls_test::Server s(id, kReply);
    TransportConfig c = config(s.url("localhost"), logs);
    c.ca_file = id.pem_path;
    SocketTransport t(c);
    Response r;
    CHECK(t.post(Request{"{\"a\":1}"}, kKey, r) == TransportStatus::Ok);
    CHECK(r.http_status == 200 && r.body == "pong");
    CHECK(s.seen.find("x-api-key: " + kKey + "\r\n") != std::string::npos);
    CHECK(s.seen.find("anthropic-version: 2023-06-01\r\n") != std::string::npos);
    CHECK(s.seen.substr(s.seen.find("\r\n\r\n")) == "\r\n\r\n{\"a\":1}");
}

void host_name_mismatch_is_refused(std::string& logs) {
    // The chain is trusted, the name is not the one asked for.
    tls_test::SelfSigned id("elsewhere.invalid", tmp("mismatch.pem"));
    tls_test::Server s(id, kReply);
    TransportConfig c = config(s.url("localhost"), logs);
    c.ca_file = id.pem_path;
    SocketTransport t(c);
    Response r;
    CHECK(t.post(Request{"{}"}, kKey, r) == TransportStatus::Failed);
    CHECK(s.seen.empty());
}

void clear_text_is_never_spoken(std::string& logs) {
    Silent plain;
    SocketTransport t(config("http://127.0.0.1:" + std::to_string(plain.port) + "/", logs));
    Response r;
    CHECK(t.post(Request{"{}"}, kKey, r) == TransportStatus::Failed);
    CHECK(!plain.accepted);   // refused before connecting
    SocketTransport ftp(config("ftp://x/", logs));
    CHECK(ftp.post(Request{"{}"}, kKey, r) == TransportStatus::Failed);
}

void silent_server_times_out_once(std::string& logs) {
    Silent s;
    SocketTransport t(config("https://127.0.0.1:" + std::to_string(s.port) + "/", logs, 300));
    Response r;
    auto t0 = std::chrono::steady_clock::now();
    CHECK(t.post(Request{"{}"}, kKey, r) == TransportStatus::Timeout);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0)
                  .count();
    CHECK(ms < 3000);   // bounded by the deadline, no retry
}

void nothing_listening_is_offline(std::string& logs) {
    int port;
    {
        Silent s;
        port = s.port;
    }
    SocketTransport t(config("https://127.0.0.1:" + std::to_string(port) + "/", logs, 1000));
    Response r;
    CHECK(t.post(Request{"{}"}, kKey, r) == TransportStatus::Offline);
}

void key_with_line_break_is_refused(std::string& logs) {
    Silent s;
    SocketTransport t(config("https://127.0.0.1:" + std::to_string(s.port) + "/", logs));
    Response r;
    CHECK(t.post(Request{"{}"}, "sk-a\r\nX-Evil: 1", r) == TransportStatus::Failed);
    CHECK(!s.accepted);
}

}  // namespace

int main() {
    CHECK(tls_available());
    CHECK(std::string(TransportConfig{}.url) == "https://api.anthropic.com/v1/messages");
    CHECK(TransportConfig{}.timeout_ms == 30000);
    CHECK(TransportConfig{}.ca_file.empty());
    std::string logs;
    self_signed_is_refused_before_sending(logs);
    trusted_server_gets_key_as_header_only(logs);
    host_name_mismatch_is_refused(logs);
    clear_text_is_never_spoken(logs);
    silent_server_times_out_once(logs);
    nothing_listening_is_offline(logs);
    key_with_line_break_is_refused(logs);
    CHECK(!logs.empty());
    CHECK(logs.find(kKey) == std::string::npos);
    CHECK(logs.find("SECRET") == std::string::npos);
    std::puts("assistant net tls: ok");
    return 0;
}
