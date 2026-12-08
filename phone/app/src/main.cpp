// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-phone (ADR-0361): serves the monitor output and the transport to a
// phone's browser on the local network. Started by the interface's "Listen
// on Phone" window; exits when its stdin reaches EOF, so it never outlives
// the interface.
//
//   sonora-phone [--control-socket PATH] [--port 8737] [--bind ADDR]
//                [--token-file PATH] [--stats-file PATH] [--test-tone]
//
// The address keeps its secret between runs (token_store.h). The line
// NEW-ADDRESS on stdin replaces it, drops every phone and prints READY again.
//
// Stdout, one line each: READY url=<url>, LISTENERS <n>, AUDIO ok|none,
// ERROR <text> (then a non-zero exit).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "audio_taps.h"
#include "http_server.h"
#include "sonora/client/socket_engine.h"
#include "sonora/phone/net_policy.h"
#include "sonora/phone/pcm_fanout.h"
#include "sonora/phone/phone_service.h"
#include "sonora/phone/token.h"
#include "stats_log.h"
#include "system_net.h"
#include "token_store.h"

using namespace sonora::phone;

namespace {

// Both are delay the phone cannot remove: a block waits to be filled, and the
// loop waits to look for it.
constexpr std::size_t kBlockFrames = 256;   // the page reads 1024-byte blocks
constexpr int kTurnMs = 5;

struct Args {
    std::string control_socket;
    uint16_t port = 8737;
    std::string bind;
    std::string token_file;
    std::string stats_file;
    bool test_tone = false;
};

uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

void say(const std::string& line) {
    std::fputs((line + "\n").c_str(), stdout);
    std::fflush(stdout);
}

int fail(const std::string& why) {
    say("ERROR " + why);
    return 1;
}

bool parse_args(int argc, char** argv, Args& out, std::string& why) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if (a == "--control-socket" && has_value) {
            out.control_socket = argv[++i];
        } else if (a == "--port" && has_value) {
            const long p = std::strtol(argv[++i], nullptr, 10);
            if (p < 1 || p > 65535) {
                why = "--port wants 1 to 65535";
                return false;
            }
            out.port = static_cast<uint16_t>(p);
        } else if (a == "--bind" && has_value) {
            out.bind = argv[++i];
        } else if (a == "--token-file" && has_value) {
            out.token_file = argv[++i];
        } else if (a == "--stats-file" && has_value) {
            out.stats_file = argv[++i];
        } else if (a == "--test-tone") {
            out.test_tone = true;
        } else {
            why = "usage: sonora-phone [--control-socket PATH] [--port N] [--bind ADDR] [--token-file PATH] "
                  "[--stats-file PATH] [--test-tone]";
            return false;
        }
    }
    return true;
}

// The address to bind and the peers it serves: --bind for tests (a
// loopback bind serves loopback peers only), else the policy's choice.
bool choose_address(const Args& args, Ipv4Net& net, std::string& why) {
    const std::vector<InterfaceInfo> interfaces = list_interfaces();
    if (args.bind.empty()) return choose_interface(interfaces, net, why);
    uint32_t a = 0;
    if (!parse_ipv4(args.bind, a)) {
        why = "--bind wants an IPv4 address";
        return false;
    }
    if ((a >> 24) == 127) {
        net = Ipv4Net{a, 0xff000000u};
        return true;
    }
    for (const InterfaceInfo& i : interfaces) {
        if (i.address == a) {
            net = Ipv4Net{a, i.mask};
            return true;
        }
    }
    why = args.bind + " is not an address of this computer";
    return false;
}

// The kept secret, or a new one when there is none to trust. One that cannot
// be saved still serves this run.
std::string kept_token(const std::string& path) {
    std::string token = load_token(path);
    if (!token.empty()) return token;
    token = make_token(&system_random);
    if (!token.empty()) store_token(path, token);
    return token;
}

// Drains the tap into s16 blocks of kBlockFrames and hands them out.
class Pump {
public:
    Pump(AudioTap& tap, PcmFanout& fanout) : tap_(tap), fanout_(fanout), samples_(kBlockFrames * 2) {}
    void run() {
        for (;;) {
            const std::size_t n = tap_.read(samples_.data(), kBlockFrames);
            if (n == 0) return;
            append_s16le(samples_.data(), n * 2, carry_);
            while (carry_.size() >= kBlockFrames * 4) {
                fanout_.push(carry_.substr(0, kBlockFrames * 4));
                carry_.erase(0, kBlockFrames * 4);
            }
        }
    }

private:
    AudioTap& tap_;
    PcmFanout& fanout_;
    std::vector<float> samples_;
    std::string carry_;
};

}  // namespace

int main(int argc, char** argv) {
    Args args;
    std::string why;
    if (!parse_args(argc, argv, args, why)) return fail(why);
    Ipv4Net net;
    if (!choose_address(args, net, why)) return fail(why);
    const std::string token_file = args.token_file.empty() ? default_token_path() : args.token_file;
    const std::string token = kept_token(token_file);
    if (token.empty()) return fail("the system gave no random bytes for the page's secret");
    const std::string authority = format_ipv4(net.address) + ":" + std::to_string(args.port);

    std::unique_ptr<AudioTap> tap;
    if (args.test_tone) {
        tap = std::make_unique<ToneTap>();
    } else {
        tap = std::make_unique<JackAudioTap>();
    }
    // Seconds per listener at the highest rate we serve: a Wi-Fi stall is
    // played late by the phone, not lost here.
    PcmFanout fanout(listener_queue_bytes(96000));

    const std::string endpoint = args.control_socket;
    PhoneService service(
        PhoneService::Config{token, authority},
        [endpoint]() {
            sonora::client::SocketEngine::Options o;
            o.endpoint = endpoint;
            o.connect_timeout_ms = 300;
            return std::make_unique<sonora::client::SocketEngine>(o);
        },
        [&tap]() { return tap->has_audio() ? tap->sample_rate() : 0u; });

    StatsLog stats(args.stats_file.empty() ? default_stats_path() : args.stats_file);
    service.set_stats_sink([&stats](const std::string& line) { stats.append(line, steady_ns()); });

    HttpServer server(HttpServer::Config{net.address, args.port, net}, service, fanout);
    if (!server.open(why)) return fail(why);
    say("READY url=http://" + authority + "/" + token);

    Pump pump(*tap, fanout);
    int listeners = -1;
    int audio = -1;
    for (;;) {
        const uint64_t now = steady_ns();
        tap->maintain(now);
        pump.run();
        service.tick(now);
        if (!server.turn(kTurnMs, STDIN_FILENO, now)) break;
        if (server.take_new_address()) {
            const std::string fresh = make_token(&system_random);
            // Unsaved, the old address would come back next time: say so instead.
            if (fresh.empty() || !store_token(token_file, fresh)) return fail("could not save a new address");
            service.set_token(fresh);
            server.drop_all();
            say("READY url=http://" + authority + "/" + fresh);
        }
        const int heard = tap->has_audio() ? 1 : 0;
        if (heard != audio) {
            audio = heard;
            say(heard ? "AUDIO ok" : "AUDIO none");
        }
        if (fanout.listeners() != listeners) {
            listeners = fanout.listeners();
            say("LISTENERS " + std::to_string(listeners));
        }
    }
    return 0;
}
