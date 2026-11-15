// SPDX-License-Identifier: GPL-3.0-or-later
//
// sync.ltc.set and the LtcSync event through the real server (ADR-0124,
// amendment of 2026-11-15; protocol 79): refusals in words, held in the
// event; an accepted chase taps its input; synthetic LTC pushed through the
// tap, as the audio thread would, comes back as a locked status with the
// timecode; off releases the tap; an engine without a tap accepts only off.
// Waits are bounded by the signal pushed, never by a clock.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/ltc_sync.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/ltc/ltc.h"
#include "sonora/session.h"
#include "sonora/sync/ltc_channel_tap.h"

namespace fs = std::filesystem;
using namespace sonora;

namespace {

int failures = 0;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            ++failures;                                                              \
        }                                                                            \
    } while (0)

constexpr std::uint32_t kTracks = 4;
constexpr std::uint32_t kPeriod = 256;

fs::path fresh(const char* name) {
    const fs::path dir = fs::temp_directory_path() / (std::string("sonora_ltc_sync_control_") + name);
    std::error_code ec;
    fs::remove_all(dir, ec);
    return dir;
}

// The replies and the latest LtcSync event, as an interface keeps them.
struct Client {
    explicit Client(InProcessEngine& e) : engine(e) {}
    InProcessEngine& engine;
    api::Inbox in;
    api::LtcSyncReport latest;
    bool have = false;

    void drain() {
        in.clear();
        engine.poll(in);
        for (const api::EngineEvent& e : in.events) {
            if (e.kind != api::EventKind::LtcSync) continue;
            std::string why;
            CHECK(api::read_ltc_sync_event(e, latest, why));
            have = true;
        }
    }

    // The reply to `seq`; the event the handler announced came before it.
    api::CommandReply set(const std::string& argument) {
        api::CommandRequest r;
        r.command = api::kLtcSyncCommand;
        r.argument = argument;
        const uint64_t seq = engine.send(r);
        for (int i = 0; i < 20000; ++i) {
            in.clear();
            engine.poll(in);
            for (const api::EngineEvent& e : in.events) {
                std::string why;
                if (e.kind == api::EventKind::LtcSync && api::read_ltc_sync_event(e, latest, why)) {
                    have = true;
                }
            }
            for (const api::CommandReply& reply : in.replies) {
                if (reply.seq == seq) return reply;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        api::CommandReply none;
        none.result = DispatchResult::UnknownCommand;
        none.message = "no reply";
        return none;
    }
};

void through_the_server() {
    const fs::path dir = fresh("server");
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = kTracks;
    Session session(cfg);
    session.create_dirs();
    sync::LtcChannelTap tap(1u << 16, 2400);
    EngineControlServer::Options opts;
    opts.ltc_tap = &tap;
    opts.output_count = 6;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    Client client(engine);

    // Standing from the start: off, nothing wrong.
    for (int i = 0; i < 20000 && !client.have; ++i) {
        client.drain();
        if (!client.have) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(client.have);
    CHECK(client.latest.status == api::LtcSyncStatus::Off && client.latest.reason.empty());

    // A new session's timecode is 25 fps: 30 is refused, and held.
    api::CommandReply r = client.set("chase 30 in=2");
    CHECK(r.result == DispatchResult::Failed);
    CHECK(r.message.find("session's timecode runs at 25") != std::string::npos);
    CHECK(client.latest.reason == r.message);
    CHECK(client.latest.settings.mode == api::LtcSyncMode::Off);
    r = client.set("chase 25 in=9");
    CHECK(r.result == DispatchResult::Failed && r.message.find("no in_9") != std::string::npos);
    r = client.set("chase twenty-five");
    CHECK(r.result == DispatchResult::Failed && r.message.find("not an LTC setting") != std::string::npos);
    CHECK(tap.input() == sync::LtcChannelTap::kNone);

    r = client.set("chase 25 in=2");
    CHECK(r.result == DispatchResult::Ok);
    CHECK(client.latest.reason.empty());
    CHECK(client.latest.settings.mode == api::LtcSyncMode::Chase && client.latest.settings.input == 2);
    CHECK(client.latest.status == api::LtcSyncStatus::NoSignal);
    CHECK(tap.input() == 1);

    // LTC on in_2, period by period, a little faster than real time; the
    // control thread drains the ring every 10 ms.
    ltc::LtcEncoder enc(48'000, ltc::LtcRate::Fps25);
    ltc::LtcTime next;
    next.h = 1;
    next.s = 30;
    std::vector<std::vector<float>> in(kTracks, std::vector<float>(kPeriod, 0.0f));
    std::vector<const float*> in_ptr;
    for (auto& c : in) in_ptr.push_back(c.data());
    const backend::AudioBlock block{in_ptr.data(), kTracks, nullptr, 0, kPeriod, 0, 0};
    bool locked = false;
    for (std::uint32_t p = 0; p < 3 * 48'000 / kPeriod && !locked; ++p) {
        next = enc.render(next, ltc::Span<float>{in[1].data(), kPeriod});
        tap.process(block);
        client.drain();
        locked = client.latest.status == api::LtcSyncStatus::Locked && client.latest.has_time;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(locked);
    CHECK(client.latest.time.h == 1 && client.latest.time.m == 0 && client.latest.time.s >= 30);

    r = client.set("off");
    CHECK(r.result == DispatchResult::Ok);
    CHECK(client.latest.status == api::LtcSyncStatus::Off);
    CHECK(tap.input() == sync::LtcChannelTap::kNone);
    engine.shutdown();
}

void without_a_tap_only_off() {
    const fs::path dir = fresh("bare");
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    InProcessEngine engine(session, nullptr, EngineControlServer::Options{});
    std::string error;
    CHECK(engine.connect(error));
    Client client(engine);
    api::CommandReply r = client.set("generate 25 out=3");
    CHECK(r.result == DispatchResult::Failed && r.message.find("without the LTC tap") != std::string::npos);
    CHECK(client.set("off").result == DispatchResult::Ok);
    engine.shutdown();
}

}  // namespace

int main() {
    through_the_server();
    without_a_tap_only_off();
    if (failures == 0) std::printf("ltc sync control: ok\n");
    return failures == 0 ? 0 : 1;
}
