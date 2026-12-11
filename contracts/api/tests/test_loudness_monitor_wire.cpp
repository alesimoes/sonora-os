// SPDX-License-Identifier: GPL-3.0-or-later
//
// loudness.monitor.source and loudness.monitor.reset (ADR-0354, protocol
// 120): every source round-trips through its argument and through the
// command codec, malformed text is refused with a reason, both are Engine
// commands in the catalogue, and the fake runs them as the engine does and
// fills the state block's tap and scope ring while a source is chosen.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/api/loudness_monitor.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

SetLoudnessMonitorSource source(MonitorSourceKind kind, std::uint32_t id = 0) {
    SetLoudnessMonitorSource s;
    s.kind = kind;
    s.strip_id = id;
    return s;
}

void versions_and_catalogue() {
    CHECK(kProtocolVersion == 122);
    CHECK(kStateLayoutVersion >= 14);
    const sonora::CommandSpec* s = sonora::find_command(kCommandLoudnessMonitorSource);
    CHECK(s != nullptr && s->takes_argument && s->domain == sonora::CommandDomain::Engine);
    const sonora::CommandSpec* r = sonora::find_command(kCommandLoudnessMonitorReset);
    CHECK(r != nullptr && !r->takes_argument && r->domain == sonora::CommandDomain::Engine);
    const auto& ids = FakeEngine::engine_commands();
    CHECK(std::find(ids.begin(), ids.end(), kCommandLoudnessMonitorSource) != ids.end());
    CHECK(std::find(ids.begin(), ids.end(), kCommandLoudnessMonitorReset) != ids.end());
}

void round_trips() {
    const std::vector<SetLoudnessMonitorSource> all = {
        source(MonitorSourceKind::Off), source(MonitorSourceKind::Master),
        source(MonitorSourceKind::Bus, 0), source(MonitorSourceKind::Bus, 7),
        source(MonitorSourceKind::Track, 0), source(MonitorSourceKind::Track, 4294967295u)};
    for (const SetLoudnessMonitorSource& s : all) {
        const CommandRequest req = monitor_source_request(s);
        CHECK(req.command == "loudness.monitor.source");
        // Through the command codec, as the interface sends it.
        std::string bytes;
        wire::encode(req, bytes);
        CommandRequest back;
        std::string error;
        CHECK(wire::decode(bytes, back, error));
        SetLoudnessMonitorSource got;
        std::string why;
        CHECK(decode_monitor_source(back.argument, got, why));
        CHECK(got == s);
    }
    CHECK(encode_monitor_source(source(MonitorSourceKind::Off)) == "off");
    CHECK(encode_monitor_source(source(MonitorSourceKind::Master, 9)) == "master");
    CHECK(encode_monitor_source(source(MonitorSourceKind::Track, 12)) == "track:12");
    CHECK(monitor_reset_request(ResetLoudnessMonitor{}).command == "loudness.monitor.reset");
    CHECK(monitor_reset_request(ResetLoudnessMonitor{}).argument.empty());
}

void malformed_is_refused() {
    const char* bad[] = {"",        "Master",     "track",   "track:",   "track:-1",
                         "track:x", "track:1x",   "bus:+2",  "aux:1",    "track:4294967296",
                         "off:1",   "track: 1",   "master:0"};
    for (const char* t : bad) {
        SetLoudnessMonitorSource got = source(MonitorSourceKind::Bus, 5);
        std::string why;
        const bool ok = decode_monitor_source(t, got, why);
        if (ok) std::fprintf(stderr, "  accepted \"%s\"\n", t);
        CHECK(!ok);
        CHECK(!why.empty());
        CHECK(got == source(MonitorSourceKind::Bus, 5));   // untouched
    }
}

struct Rig {
    FakeEngine e;
    Inbox in;
    std::string error;

    Rig() : e(config()) { CHECK(e.connect(error)); }

    static FakeEngine::Config config() {
        FakeEngine::Config c;
        c.tracks = 2;
        return c;
    }

    CommandReply send(const CommandRequest& r) {
        const std::uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
    }
};

void fake_engine() {
    Rig rig;
    const ScopeRing* ring = rig.e.state().scope_ring();
    CHECK(ring != nullptr);
    if (ring == nullptr) return;
    CHECK(ring->source_kind.load() == static_cast<std::uint32_t>(MonitorSourceKind::Off));
    CHECK(rig.e.state().monitor_tap().integrated == -200.0f);

    CommandReply c = rig.send(monitor_source_request(source(MonitorSourceKind::Track, 1)));
    CHECK(c.result == DispatchResult::Ok);
    CHECK(ring->source_kind.load() == static_cast<std::uint32_t>(MonitorSourceKind::Track));
    CHECK(ring->source_id.load() == 1);
    const std::uint32_t gen = ring->generation.load();
    CHECK(gen != 0);

    c = rig.send(monitor_source_request(source(MonitorSourceKind::Track, 2)));
    CHECK(c.result == DispatchResult::Failed && c.message.find("no track 3") != std::string::npos);
    c = rig.send(monitor_source_request(source(MonitorSourceKind::Bus, 0)));
    CHECK(c.result == DispatchResult::Failed);
    CHECK(ring->source_id.load() == 1);   // a refusal changes nothing

    CommandRequest junk = monitor_source_request(source(MonitorSourceKind::Master));
    junk.argument = "sideways";
    c = rig.send(junk);
    CHECK(c.result == DispatchResult::Failed && !c.message.empty());

    c = rig.send(monitor_reset_request(ResetLoudnessMonitor{}));
    CHECK(c.result == DispatchResult::Ok);
    CHECK(ring->generation.load() != gen);

    c = rig.send(monitor_source_request(source(MonitorSourceKind::Off)));
    CHECK(c.result == DispatchResult::Ok);
    CHECK(ring->source_kind.load() == static_cast<std::uint32_t>(MonitorSourceKind::Off));
}

}  // namespace

int main() {
    versions_and_catalogue();
    round_trips();
    malformed_is_refused();
    fake_engine();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("loudness monitor wire: ok");
    return 0;
}
