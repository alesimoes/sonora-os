// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone page's routes and the engine link behind them (ADR-0361
// sections 3 and 5). Neutral: phone/app owns the sockets and calls handle()
// with each parsed request and tick() every turn of its loop.
//
// Routes, <t> the token:  GET /<t>        the page
//                         GET /<t>/manifest.webmanifest, /<t>/icon.png
//                         GET /<t>/state  "<word> <playhead> <rate>"
//                         GET /<t>/pcm    s16le stereo, X-Sample-Rate
//                         POST /<t>/play, /<t>/stop (X-Sonora: 1), as /state
// <word> is stopped, rolling, recording, ready or offline. Anything else,
// a wrong token or Host included, is a bare 404.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "sonora/api/engine_control.h"
#include "sonora/phone/http_request.h"

namespace sonora::phone {

struct HttpResponse {
    int status = 404;
    std::string content_type;
    std::string body;
    // /pcm: the head only, then the stream until the connection closes.
    bool stream = false;
    uint32_t stream_rate = 0;
};

// The status line and headers, ending in the blank line.
std::string response_head(const HttpResponse& r);

class PhoneService {
public:
    // A new engine link per attempt: EngineControl allows nothing after a
    // connect() that failed.
    using EngineFactory = std::function<std::unique_ptr<api::EngineControl>()>;

    struct Config {
        std::string token;
        std::string authority;   // "a.b.c.d:port", what Host must say
        uint64_t reconnect_ns = 2'000'000'000;
    };

    PhoneService(Config config, EngineFactory engines, std::function<uint32_t()> pcm_rate);

    HttpResponse handle(const HttpRequest& request, uint64_t now_ns);
    // "New address": from here on only `token` is answered.
    void set_token(std::string token) { config_.token = std::move(token); }
    // Where the page's stats lines go (ADR-0361 section 9): one printable
    // ASCII line each, already capped by the parser. None set: dropped.
    using StatsSink = std::function<void(const std::string&)>;
    void set_stats_sink(StatsSink sink) { stats_ = std::move(sink); }
    // Polls the engine and connects again when the link is down.
    void tick(uint64_t now_ns);
    std::string state_line(uint64_t now_ns);

private:
    HttpResponse return_to_start(uint64_t now_ns);
    HttpResponse send_transport(const char* command, uint64_t now_ns);
    HttpResponse text(const std::string& body) const;

    Config config_;
    EngineFactory engines_;
    std::function<uint32_t()> pcm_rate_;
    StatsSink stats_;
    std::unique_ptr<api::EngineControl> engine_;
    uint64_t next_try_ns_ = 0;
};

}  // namespace sonora::phone
