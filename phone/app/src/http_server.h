// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-phone's sockets (ADR-0361 section 5): one listening IPv4 socket on
// one address, at most 8 connections, one request each, peers outside the
// subnet closed at accept, a request that does not complete in time closed.
// Everything runs on the caller's thread, one poll() per turn.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/phone/net_policy.h"
#include "sonora/phone/pcm_fanout.h"
#include "sonora/phone/phone_service.h"

namespace sonora::phone {

constexpr int kMaxConnections = 8;

class HttpServer {
public:
    struct Config {
        uint32_t address = 0;   // host order
        uint16_t port = 8737;
        Ipv4Net peers;
    };

    HttpServer(Config config, PhoneService& service, PcmFanout& fanout);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    // Binds and listens; a busy port is an error, never another port.
    bool open(std::string& error);
    // Waits up to `wait_ms` for the sockets or `stdin_fd`, then serves what
    // is ready. False once stdin reached EOF: the helper's cue to exit.
    bool turn(int wait_ms, int stdin_fd, uint64_t now_ns);
    // True once after the interface asked for a new address on stdin.
    bool take_new_address();
    // Closes every connection: whoever held the old address is cut off.
    void drop_all();

private:
    struct Connection {
        int fd = -1;
        uint64_t opened_ns = 0;
        uint64_t progress_ns = 0;
        std::string in;
        std::string out;
        bool answered = false;   // the request was taken; nothing more is read
        int listener = -1;       // >= 0: a /pcm stream
    };

    void accept_one(uint64_t now_ns);
    void read_from(Connection& c, uint64_t now_ns);
    void answer(Connection& c, uint64_t now_ns);
    void write_to(Connection& c, uint64_t now_ns);
    bool expired(const Connection& c, uint64_t now_ns) const;
    void close(Connection& c);

    Config config_;
    PhoneService& service_;
    PcmFanout& fanout_;
    int listen_fd_ = -1;
    std::string commands_;   // what the interface has written and not been taken
    std::vector<Connection> connections_;
};

}  // namespace sonora::phone
