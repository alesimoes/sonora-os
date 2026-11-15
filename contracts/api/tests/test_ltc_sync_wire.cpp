// SPDX-License-Identifier: GPL-3.0-or-later
//
// LTC sync on the wire (ADR-0124, amendment of 2026-11-15; protocol 79):
// sync.ltc.set's argument reads back to the same settings and refuses in
// words, the shared checks refuse what the engine refuses, the LtcSync event
// round-trips through the codec and what this version cannot show is
// refused by the decoder, and FakeEngine keeps the engine's rules.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/ltc_sync.h"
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

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

void argument_round_trip() {
    CHECK(kProtocolVersion >= 79);
    const sonora::CommandSpec* spec = sonora::find_command(kLtcSyncCommand);
    CHECK(spec != nullptr && spec->takes_argument && sonora::is_engine_command(kLtcSyncCommand));

    LtcSyncSettings s;
    std::string why;
    CHECK(parse_ltc_sync("off", s, why) && s == LtcSyncSettings{});
    for (uint32_t r = 0; r <= kLastLtcSyncRate; ++r) {
        LtcSyncSettings chase;
        chase.mode = LtcSyncMode::Chase;
        chase.rate = static_cast<LtcSyncRate>(r);
        chase.input = 18;
        LtcSyncSettings back;
        CHECK(parse_ltc_sync(format_ltc_sync(chase), back, why) && back == chase);
        LtcSyncSettings gen;
        gen.mode = LtcSyncMode::Generate;
        gen.rate = static_cast<LtcSyncRate>(r);
        gen.output = 20;
        CHECK(parse_ltc_sync(format_ltc_sync(gen), back, why) && back == gen);
    }
    CHECK(format_ltc_sync(LtcSyncSettings{}) == "off");
    LtcSyncSettings df;
    CHECK(parse_ltc_sync("chase 29.97df in=3", df, why));
    CHECK(df.rate == LtcSyncRate::Fps2997Drop && df.input == 3 && df.output == 0);
}

void arguments_refused() {
    LtcSyncSettings s;
    s.mode = LtcSyncMode::Chase;
    s.input = 7;
    const LtcSyncSettings kept = s;
    std::string why;
    for (const char* bad : {"", "on", "chase", "chase 25", "chase 25 in=3 now", "chase 25  in=3",
                            "generate 25 in=3", "chase 25 out=3", "chase 25 in=0", "chase 25 in=",
                            "chase 25 in=65536", "chase 25 in=x", "chase 25 in=-1", "Chase 25 in=1"}) {
        why.clear();
        CHECK(!parse_ltc_sync(bad, s, why) && !why.empty());
        CHECK(s == kept);
    }
    why.clear();
    CHECK(!parse_ltc_sync("chase 29.97 in=1", s, why) && mentions(why, "24, 25, 29.97df or 30"));
    why.clear();
    CHECK(!parse_ltc_sync("generate 25 out=0", s, why) && mentions(why, "out=1"));
}

void shared_checks() {
    const LtcSyncRate r25 = LtcSyncRate::Fps25;
    std::string why;
    LtcSyncSettings s;
    CHECK(check_ltc_sync(s, 0, 0, nullptr, "23.976", why));  // off always passes
    s.mode = LtcSyncMode::Chase;
    s.input = 18;
    CHECK(check_ltc_sync(s, 18, 20, &r25, "25", why));
    CHECK(!check_ltc_sync(s, 17, 20, &r25, "25", why) && mentions(why, "no in_18"));
    s.rate = LtcSyncRate::Fps30;
    CHECK(!check_ltc_sync(s, 18, 20, &r25, "25", why) && mentions(why, "runs at 25"));
    CHECK(!check_ltc_sync(s, 18, 20, nullptr, "23.976", why) && mentions(why, "23.976"));
    s = LtcSyncSettings{};
    s.mode = LtcSyncMode::Generate;
    s.output = 2;
    CHECK(!check_ltc_sync(s, 18, 20, &r25, "25", why) && mentions(why, "monitor mix"));
    s.output = 21;
    CHECK(!check_ltc_sync(s, 18, 20, &r25, "25", why) && mentions(why, "no out_21"));
    s.output = 20;
    CHECK(check_ltc_sync(s, 18, 20, &r25, "25", why));
}

void event_round_trip() {
    CHECK(static_cast<uint32_t>(EventKind::LtcSync) == 13);
    LtcSyncReport r;
    r.settings.mode = LtcSyncMode::Chase;
    r.settings.rate = LtcSyncRate::Fps2997Drop;
    r.settings.input = 18;
    r.status = LtcSyncStatus::FreeWheel;
    r.has_time = true;
    r.time = {23, 59, 59, 29};
    r.reason = "held";
    r.trouble = kLtcInputAbsent | kLtcInputOverrun;
    std::string bytes, error;
    wire::encode(ltc_sync_event(r), bytes);
    EngineEvent e;
    CHECK(wire::decode(bytes, e, error));
    LtcSyncReport back;
    CHECK(read_ltc_sync_event(e, back, error));
    CHECK(back.settings == r.settings && back.status == r.status && back.has_time);
    CHECK(back.time == r.time && back.reason == "held");
    CHECK(back.trouble == (kLtcInputAbsent | kLtcInputOverrun));
    CHECK(ltc_trouble_text(back.trouble) ==
          "the chased input is not connected; LTC input samples were dropped");
    CHECK(ltc_trouble_text(0).empty());
    CHECK(format_ltc_time(back.time, back.settings.rate) == "23:59:59;29");
    CHECK(format_ltc_time(LtcSyncTime{1, 0, 0, 0}, LtcSyncRate::Fps25) == "01:00:00:00");

    // No time: frame 0; generate's output in the high half of `insert`.
    LtcSyncReport g;
    g.settings.mode = LtcSyncMode::Generate;
    g.settings.output = 20;
    g.status = LtcSyncStatus::Idle;
    wire::encode(ltc_sync_event(g), bytes);
    CHECK(wire::decode(bytes, e, error) && read_ltc_sync_event(e, back, error));
    CHECK(!back.has_time && back.settings == g.settings && back.status == LtcSyncStatus::Idle);
}

void decoder_refuses_what_it_cannot_show() {
    const auto refused = [](EngineEvent e, const char* words) {
        std::string bytes, error;
        wire::encode(e, bytes);
        EngineEvent out;
        const bool ok = wire::decode(bytes, out, error);
        if (ok || !mentions(error, words)) {
            std::fprintf(stderr, "  decoder said \"%s\"\n", error.c_str());
            return false;
        }
        return true;
    };
    const EngineEvent good = ltc_sync_event(LtcSyncReport{});
    EngineEvent e = good;
    e.flags = kLastLtcSyncStatus + 1;
    CHECK(refused(e, "flags"));
    e = good;
    e.flags = (kLastLtcSyncMode + 1) << 8;
    CHECK(refused(e, "flags"));
    e = good;
    e.flags = (kLastLtcSyncRate + 1) << 16;
    CHECK(refused(e, "flags"));
    e = good;
    e.flags = 1u << 27;  // past the trouble bits this version defines
    CHECK(refused(e, "flags"));
    e = good;
    e.frame = kLtcTimeKnown | 24u << 24;
    CHECK(refused(e, "timecode"));
    e = good;
    e.frame = 5;  // a time without its known bit
    CHECK(refused(e, "timecode"));
    e = good;
    e.insert = 1ull << 40;
    CHECK(refused(e, "16 bits"));
    e = good;
    e.track = 3;
    CHECK(refused(e, "track"));
}

// The fake, through its own wire, as an interface meets it.
struct Rig {
    FakeEngine e{config()};
    Inbox in;
    std::string error;

    static FakeEngine::Config config() {
        FakeEngine::Config c;
        c.tracks = 4;
        c.outputs = 6;
        return c;
    }

    Rig() { CHECK(e.connect(error)); }

    // The reply, and the LtcSync event standing after it.
    CommandReply run(const char* arg, LtcSyncReport& now) {
        CommandRequest r;
        r.command = kLtcSyncCommand;
        r.argument = arg;
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const EngineEvent& ev : in.events) {
            std::string why;
            if (ev.kind == EventKind::LtcSync) CHECK(read_ltc_sync_event(ev, now, why));
        }
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }
};

void fake_keeps_the_rules() {
    Rig rig;
    // Standing from connect: off.
    bool standing = false;
    rig.in.clear();
    rig.e.poll(rig.in);
    for (const EngineEvent& ev : rig.in.events) standing = standing || ev.kind == EventKind::LtcSync;
    CHECK(standing);

    LtcSyncReport now;
    CommandReply r = rig.run("chase 30 in=2", now);
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "runs at 25"));
    CHECK(now.reason == r.message && now.settings.mode == LtcSyncMode::Off);
    r = rig.run("generate 25 out=5", now);
    CHECK(r.result == DispatchResult::Ok);
    CHECK(now.reason.empty() && now.status == LtcSyncStatus::Idle && now.settings.output == 5);
    r = rig.run("chase 25 in=5", now);
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "no in_5"));
    // A refusal keeps the settings in force.
    CHECK(now.settings.mode == LtcSyncMode::Generate && now.settings.output == 5);
    r = rig.run("off", now);
    CHECK(r.result == DispatchResult::Ok && now.status == LtcSyncStatus::Off && now.reason.empty());
}

}  // namespace

int main() {
    argument_round_trip();
    arguments_refused();
    shared_checks();
    event_round_trip();
    decoder_refuses_what_it_cannot_show();
    fake_keeps_the_rules();
    if (failures == 0) std::printf("ltc sync wire: ok\n");
    return failures == 0 ? 0 : 1;
}
