// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rate switch's decision (ADR-0270) on a fake server: with no server
// the restart is the switch; a server that moves stops the stream and the
// engine restarts; one that does not move is put back as it was and the
// refusal names the rates; one that cannot be asked changes nothing. Then
// the restart's command line and SONORA_FORCED_RATE's parse.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/rate_switch.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

// A server whose stream stops `after` looks after a force that moves it.
struct FakeServer final : ServerRate {
    std::vector<uint32_t> forced;
    std::vector<bool> allowed;  // each allow_session_rates() call
    bool askable = true;
    bool moves = true;
    int after = 3;
    int looks = 0;
    bool stream_stopped = false;

    bool force(uint32_t rate, std::string& why) override {
        if (!askable) {
            why = "pw-metadata is not installed";
            return false;
        }
        forced.push_back(rate);
        looks = 0;
        return true;
    }
    bool allow_session_rates(bool on, std::string& why) override {
        if (!askable) {
            why = "pw-metadata is not installed";
            return false;
        }
        allowed.push_back(on);
        return true;
    }
    bool stopped() {
        if (moves && !forced.empty() && ++looks >= after) stream_stopped = true;
        return stream_stopped;
    }
};

RateSwitch::Hooks hooks(FakeServer* server, bool streaming) {
    RateSwitch::Hooks h;
    h.server = server;
    h.streaming = [streaming]() { return streaming; };
    if (server != nullptr) h.stopped = [server]() { return server->stopped(); };
    h.pause = []() {};
    h.steps = 10;
    h.running_rate = 48000;
    return h;
}

void no_server_restarts() {
    RateSwitch s(hooks(nullptr, true));
    std::string why;
    CHECK(s.restart_rate() == 0 && !s.switching());
    CHECK(s.request(44100, why));
    CHECK(s.restart_rate() == 44100 && !s.forced());
}

void a_server_that_moves() {
    FakeServer server;
    RateSwitch s(hooks(&server, true));
    std::string why;
    CHECK(s.request(96000, why));
    CHECK(server.forced.size() == 1 && server.forced[0] == 96000);
    CHECK(server.allowed.size() == 1 && server.allowed[0]);
    // The stopped stream is the switch's, not a failure to leave on.
    CHECK(s.switching() && s.restart_rate() == 96000 && s.forced());
}

void a_server_that_stays() {
    FakeServer server;
    server.moves = false;
    RateSwitch::Hooks h = hooks(&server, true);
    h.forced_at_start = 88200;
    RateSwitch s(std::move(h));
    std::string why;
    CHECK(!s.request(44100, why));
    // Put back as this process found it: the force it started with.
    CHECK(server.forced.size() == 2 && server.forced[0] == 44100 && server.forced[1] == 88200);
    // A force this process started with is kept, so are its allowed rates.
    CHECK(server.allowed.size() == 1);
    CHECK(!s.switching() && s.restart_rate() == 0);
    CHECK(mentions(why, "stayed at 48000 Hz") && mentions(why, "44100 Hz"));
}

// The owner's host (2026-11-16): the stream stopped, but the graph a new
// client sees is not at the rate. Refused, and the server given back: no
// force, its own allowed rates.
void a_stream_that_stops_on_a_graph_that_stayed() {
    FakeServer server;
    RateSwitch::Hooks h = hooks(&server, true);
    int asked = 0;
    h.runs_at = [&asked](uint32_t) {
        ++asked;
        return false;
    };
    RateSwitch s(std::move(h));
    std::string why;
    CHECK(!s.request(44100, why));
    CHECK(asked > 0 && server.stream_stopped);
    CHECK(server.forced.size() == 2 && server.forced[0] == 44100 && server.forced[1] == 0);
    CHECK(server.allowed.size() == 2 && server.allowed[0] && !server.allowed[1]);
    CHECK(!s.switching() && s.restart_rate() == 0 && mentions(why, "stayed at 48000 Hz"));

    // The graph reaching the rate a few looks later is a switch.
    FakeServer later;
    RateSwitch::Hooks l = hooks(&later, true);
    int looks = 0;
    l.runs_at = [&looks](uint32_t rate) { return rate == 44100 && ++looks >= 2; };
    RateSwitch t(std::move(l));
    CHECK(t.request(44100, why) && t.restart_rate() == 44100 && looks == 2);
}

void a_server_that_cannot_be_asked() {
    FakeServer server;
    server.askable = false;
    RateSwitch s(hooks(&server, true));
    std::string why;
    CHECK(!s.request(44100, why));
    CHECK(server.forced.empty() && !s.switching() && s.restart_rate() == 0);
    CHECK(mentions(why, "could not be asked") && mentions(why, "pw-metadata"));
}

void no_stream_to_watch() {
    // No device open: the server takes the rate when the next engine opens it.
    FakeServer server;
    server.moves = false;
    RateSwitch s(hooks(&server, false));
    std::string why;
    CHECK(s.request(88200, why));
    CHECK(server.forced.size() == 1 && s.restart_rate() == 88200);
}

void restart_line() {
    const std::vector<std::string> args = {"/usr/bin/sonora-engine", "--rate", "48000", "--headless",
                                           "--sessions", "/s", "--rate", "96000"};
    const std::vector<std::string> next = restart_arguments(args, 44100);
    const std::vector<std::string> want = {"/usr/bin/sonora-engine", "--headless", "--sessions", "/s",
                                           "--rate", "44100"};
    CHECK(next == want);
    CHECK(restart_arguments({"sonora-engine"}, 88200) ==
          (std::vector<std::string>{"sonora-engine", "--rate", "88200"}));
}

void forced_rate_parse() {
    CHECK(forced_rate_from(nullptr) == 0);
    CHECK(forced_rate_from("") == 0);
    CHECK(forced_rate_from("44100") == 44100);
    CHECK(forced_rate_from("44.1k") == 0);
    CHECK(forced_rate_from("9999999") == 0);
}

}  // namespace

int main() {
    no_server_restarts();
    a_server_that_moves();
    a_server_that_stays();
    a_stream_that_stops_on_a_graph_that_stayed();
    a_server_that_cannot_be_asked();
    no_stream_to_watch();
    restart_line();
    forced_rate_parse();
    if (failures == 0) std::printf("rate_switch: all passed\n");
    return failures == 0 ? 0 : 1;
}
