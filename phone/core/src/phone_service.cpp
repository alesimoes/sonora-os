// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/phone/phone_service.h"

#include <utility>

#include "sonora/api/messages.h"
#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"
#include "sonora/phone/page.h"
#include "sonora/phone/token.h"

namespace sonora::phone {

namespace {

const char* reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 503: return "Service Unavailable";
        default: return "Not Found";
    }
}

// The page is inline script and style and talks only to us: nothing else
// may load, frame it, or be posted to.
constexpr const char* kPolicy =
    "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
    "connect-src 'self'; img-src 'self' data:; manifest-src 'self'; base-uri 'none'; "
    "form-action 'none'; frame-ancestors 'none'";

HttpResponse not_found() { return HttpResponse{}; }

HttpResponse file(const char* type, std::string body) {
    HttpResponse r;
    r.status = 200;
    r.content_type = type;
    r.body = std::move(body);
    return r;
}

}  // namespace

std::string response_head(const HttpResponse& r) {
    std::string h = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\n";
    h += "Cache-Control: no-store\r\n";
    h += "Referrer-Policy: no-referrer\r\n";
    h += "X-Content-Type-Options: nosniff\r\n";
    h += std::string("Content-Security-Policy: ") + kPolicy + "\r\n";
    h += "Connection: close\r\n";
    if (!r.content_type.empty()) h += "Content-Type: " + r.content_type + "\r\n";
    if (r.stream) {
        h += "X-Sample-Rate: " + std::to_string(r.stream_rate) + "\r\n";
    } else {
        h += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    }
    h += "\r\n";
    return h;
}

PhoneService::PhoneService(Config config, EngineFactory engines, std::function<uint32_t()> pcm_rate)
    : config_(std::move(config)), engines_(std::move(engines)), pcm_rate_(std::move(pcm_rate)) {}

void PhoneService::tick(uint64_t now_ns) {
    if (!engine_ && now_ns >= next_try_ns_ && engines_) {
        next_try_ns_ = now_ns + config_.reconnect_ns;
        std::unique_ptr<api::EngineControl> e = engines_();
        std::string error;
        if (e && e->connect(error)) engine_ = std::move(e);
    }
    if (!engine_) return;
    // Replies are not waited for: the page reads the outcome from /state.
    api::Inbox inbox;
    engine_->poll(inbox);
}

std::string PhoneService::state_line(uint64_t now_ns) {
    const char* word = "offline";
    uint64_t playhead = 0;
    uint32_t rate = 0;
    if (engine_ && engine_->state().engine_alive(now_ns)) {
        const api::TransportSnapshot t = engine_->state().transport();
        if (!t.stale) {
            playhead = t.playhead;
            rate = engine_->hello().sample_rate;
            if (t.state == api::TransportState::Recording) {
                word = "recording";
            } else if ((t.transport_flags & api::kTransportRecordReady) != 0) {
                word = "ready";
            } else if (t.state == api::TransportState::Rolling) {
                word = "rolling";
            } else {
                word = "stopped";
            }
        }
    }
    // The page warns on "0": a stream with nothing behind it plays silence.
    const bool audible = pcm_rate_ && pcm_rate_() != 0;
    return std::string(word) + " " + std::to_string(playhead) + " " + std::to_string(rate) +
           (audible ? " 1" : " 0");
}

HttpResponse PhoneService::text(const std::string& body) const {
    HttpResponse r;
    r.status = 200;
    r.content_type = "text/plain; charset=utf-8";
    r.body = body;
    return r;
}

HttpResponse PhoneService::return_to_start(uint64_t now_ns) {
    // The engine refuses a locate during a take but keeps record-ready
    // across one, so the phone's own refusal while ready is made here, from
    // the engine's published state (ADR-0361 section 3).
    const std::string line = state_line(now_ns);
    if (line.rfind("stopped ", 0) != 0 && line.rfind("rolling ", 0) != 0) return text(line);
    return send_transport("transport.return_to_zero", now_ns);
}

HttpResponse PhoneService::send_transport(const char* command, uint64_t now_ns) {
    // Never transport.play or stop: the engine refuses the playback-only
    // pair around a take (ADR-0361 section 3).
    if (engine_) {
        api::CommandRequest q;
        q.command = command;
        q.target = -1;
        engine_->send(q);
    }
    return text(state_line(now_ns));
}

HttpResponse PhoneService::handle(const HttpRequest& req, uint64_t now_ns) {
    if (req.host != config_.authority) return not_found();
    if (req.has_origin && req.origin != "http://" + config_.authority) return not_found();
    const std::size_t slash = req.target.find('/', 1);
    const std::string segment =
        req.target.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
    if (!tokens_equal(config_.token, segment)) return not_found();
    const std::string rest = slash == std::string::npos ? std::string() : req.target.substr(slash);
    const bool get = req.method == "GET";
    if (get && (rest.empty() || rest == "/")) return file("text/html; charset=utf-8", page_html());
    if (get && rest == "/manifest.webmanifest") return file("application/manifest+json", page_manifest());
    if (get && rest == "/icon.png") return file("image/png", page_icon());
    if (get && rest == "/state") return text(state_line(now_ns));
    if (get && rest == "/pcm") {
        const uint32_t rate = pcm_rate_ ? pcm_rate_() : 0;
        if (rate == 0) {
            HttpResponse r = text("no audio");
            r.status = 503;
            return r;
        }
        HttpResponse r;
        r.status = 200;
        r.content_type = "application/octet-stream";
        r.stream = true;
        r.stream_rate = rate;
        return r;
    }
    // A form or an image tag on another page cannot set a header: POST with
    // X-Sonora is what only our own page sends.
    if (req.method == "POST" && req.x_sonora == "1") {
        if (rest == "/play") return send_transport("transport.playback_start", now_ns);
        if (rest == "/stop") return send_transport("transport.playback_stop", now_ns);
        if (rest == "/start") return return_to_start(now_ns);
        if (rest == "/stats") {
            // A log line must stay one line of plain text, whatever was sent.
            std::string line = req.body;
            for (char& c : line) {
                if (c < 0x20 || c > 0x7e) c = '?';
            }
            if (stats_) stats_(line);
            return text("ok");
        }
    }
    return not_found();
}

}  // namespace sonora::phone
