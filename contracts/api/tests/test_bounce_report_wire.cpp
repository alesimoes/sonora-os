// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0306 (protocol 109): the bounce report's words round trip, an old
// one-line text still reads, the new state is defined on the wire, and the
// fake gates stop_on_dropout and the report on mix.bounce.dropouts.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "sonora/api/bounce.h"
#include "sonora/api/bounce_report.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace sonora::api;

namespace {

bool same(const BounceReport& a, const BounceReport& b) {
    if (a.line != b.line || a.dropout_count != b.dropout_count ||
        a.absolute_path != b.absolute_path || a.dropouts.size() != b.dropouts.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.dropouts.size(); ++i) {
        if (a.dropouts[i].frame != b.dropouts[i].frame || a.dropouts[i].kind != b.dropouts[i].kind) {
            return false;
        }
    }
    return true;
}

int report_round_trip() {
    BounceReport r;
    r.line = "Bounced Files/My Mix = final.wav";
    r.dropout_count = 3;
    r.dropouts = {{48000, BounceDropoutKind::AudioDevice},
                  {96000, BounceDropoutKind::Plugin},
                  {144000, BounceDropoutKind::Disk}};
    r.absolute_path = "/home/me/Sessions/a b/Bounced Files/My Mix = final.wav";
    const std::string text = format_bounce_report(r);
    CHECK(text == "Bounced Files/My Mix = final.wav\ndropouts=3 dropout_at=48000,96000,144000 "
                  "dropout_kind=1,2,0 path=/home/me/Sessions/a b/Bounced Files/My Mix = final.wav");
    BounceReport back;
    std::string why;
    CHECK(parse_bounce_report(text, back, why));
    CHECK(same(r, back));

    // An engine without the capability: one line, read as no dropouts.
    CHECK(parse_bounce_report("Bounced Files/Mix.wav", back, why));
    CHECK(back.line == "Bounced Files/Mix.wav" && back.dropout_count == 0 &&
          back.dropouts.empty() && back.absolute_path.empty());
    CHECK(format_bounce_report(back) == "Bounced Files/Mix.wav");

    // A clean bounce with its absolute path.
    BounceReport ok;
    ok.line = "Bounced Files/Mix.wav";
    ok.absolute_path = "/s/Bounced Files/Mix.wav";
    CHECK(format_bounce_report(ok) == "Bounced Files/Mix.wav\ndropouts=0 path=/s/Bounced Files/Mix.wav");
    CHECK(parse_bounce_report(format_bounce_report(ok), back, why) && same(ok, back));
    return 0;
}

int report_cap() {
    // 300 dropouts: the count stays exact, the first 256 positions travel.
    BounceReport r;
    r.line = "Bounced Files/Long.wav";
    r.dropout_count = 300;
    for (uint64_t i = 0; i < 300; ++i) r.dropouts.push_back({i * 512, BounceDropoutKind::Tap});
    BounceReport back;
    std::string why;
    CHECK(parse_bounce_report(format_bounce_report(r), back, why));
    CHECK(back.dropout_count == 300 && back.dropouts.size() == kBounceMaxDropouts);
    CHECK(back.dropouts[255].frame == 255 * 512 && back.dropouts[255].kind == BounceDropoutKind::Tap);

    std::string list = "0";
    for (int i = 1; i < 257; ++i) list += ",0";
    CHECK(!parse_bounce_report("x\ndropouts=300 dropout_at=" + list + " dropout_kind=" + list,
                               back, why));
    return 0;
}

int report_refusals() {
    BounceReport back;
    std::string why;
    const char* const bad[] = {
        "x\ndropout_at=1 dropout_kind=1",               // no count
        "x\ndropouts=1 dropout_at=1",                   // lists of two lengths
        "x\ndropouts=1 dropout_at=1,2 dropout_kind=1,1", // more positions than dropouts
        "x\ndropouts=1 dropout_at=1 dropout_kind=5",    // undefined kind
        "x\ndropouts=-1",
        "x\ndropouts=1 dropout_at=1, dropout_kind=1",
        "x\ndropouts=0 loudness=3",                     // unknown word
        "x\ndropouts=0 path=relative/file.wav",
        "x\ndropouts",
    };
    for (const char* t : bad) {
        why.clear();
        if (parse_bounce_report(t, back, why) || why.empty()) {
            std::fprintf(stderr, "accepted: %s\n", t);
            return 1;
        }
    }
    return 0;
}

int finish_policy() {
    const std::vector<BounceDropout> two = {{1000, BounceDropoutKind::AudioDevice},
                                            {5000, BounceDropoutKind::Plugin}};
    std::string text;
    BounceReport back;
    std::string why;
    CHECK(bounce_finish("Bounced Files/A.wav", "/s/Bounced Files/A.wav", 0, {}, false, text) ==
          BounceState::Done);
    CHECK(parse_bounce_report(text, back, why) && back.line == "Bounced Files/A.wav" &&
          back.dropout_count == 0 && back.absolute_path == "/s/Bounced Files/A.wav");

    // Default: kept, flagged, never Done; order kept.
    CHECK(bounce_finish("Bounced Files/A.wav", "/s/Bounced Files/A.wav", 2, two, false, text) ==
          BounceState::FinishedWithDropouts);
    CHECK(parse_bounce_report(text, back, why) && back.dropout_count == 2 &&
          back.dropouts.size() == 2 && back.dropouts[0].frame == 1000 &&
          back.dropouts[1].kind == BounceDropoutKind::Plugin && !back.absolute_path.empty());

    // stop_on_dropout: Failed, the first dropout, no path.
    CHECK(bounce_finish("Bounced Files/A.wav", "/s/Bounced Files/A.wav", 2, two, true, text) ==
          BounceState::Failed);
    CHECK(parse_bounce_report(text, back, why) && back.dropout_count == 2 &&
          back.dropouts.size() == 1 && back.dropouts[0].frame == 1000 && back.absolute_path.empty());
    return 0;
}

int the_measure_travels() {
    BounceMeasure m;
    m.present = true;
    m.lufs = -1150;
    m.true_peak = -100;
    m.gain = 325;
    m.short_by = 250;
    std::string text, why;
    CHECK(bounce_finish("Bounced Files/A.wav", "/s/Bounced Files/A.wav", 0, {}, false, text, m) ==
          BounceState::Done);
    CHECK(text == "Bounced Files/A.wav\ndropouts=0 lufs=-1150 true_peak=-100 gain=325 short_by=250 "
                  "path=/s/Bounced Files/A.wav");
    BounceReport back;
    CHECK(parse_bounce_report(text, back, why));
    CHECK(back.measure.present && back.measure.lufs == -1150 && back.measure.true_peak == -100 &&
          back.measure.gain == 325 && back.measure.short_by == 250);
    CHECK(back.absolute_path == "/s/Bounced Files/A.wav");
    // On target: no short_by. With dropouts the measure is there too.
    m.short_by = 0;
    CHECK(bounce_finish("A.wav", "/s/A.wav", 1, {{5, BounceDropoutKind::Disk}}, false, text, m) ==
          BounceState::FinishedWithDropouts);
    CHECK(text.find("short_by") == std::string::npos);
    CHECK(parse_bounce_report(text, back, why) && back.measure.present && back.measure.short_by == 0);
    // Nothing kept: nothing measured. None sent: none present.
    CHECK(bounce_finish("A.wav", "/s/A.wav", 1, {{5, BounceDropoutKind::Disk}}, true, text, m) ==
          BounceState::Failed);
    CHECK(text.find("lufs") == std::string::npos);
    CHECK(parse_bounce_report("A.wav\ndropouts=0 path=/s/A.wav", back, why) && !back.measure.present);
    for (const char* bad : {"x\ndropouts=0 lufs=-900", "x\ndropouts=0 lufs=-9.0 true_peak=0 gain=0",
                            "x\ndropouts=0 lufs=- true_peak=0 gain=0",
                            "x\ndropouts=0 lufs=-900 lufs=-900 true_peak=0 gain=0",
                            "x\ndropouts=0 lufs=-900 true_peak=0 gain=0 short_by=-1",
                            "x\ndropouts=0 lufs=-900 true_peak=0 gain=200000"}) {
        why.clear();
        CHECK(!parse_bounce_report(bad, back, why) && !why.empty());
    }
    return 0;
}

int argument_and_state() {
    CHECK(std::strcmp(kCapabilityBounceDropouts, "mix.bounce.dropouts") == 0);
    CHECK(static_cast<uint32_t>(BounceState::FinishedWithDropouts) == 4 && kLastBounceState == 4);
    BounceOptions o;
    o.mode = BounceMode::RealTime;
    o.stop_on_dropout = true;
    o.name = "Take";
    const std::string arg = format_bounce_argument(o);
    CHECK(arg.find(" stop_on_dropout=1") != std::string::npos);
    BounceOptions back;
    std::string why;
    CHECK(parse_bounce_argument(arg, back, why) && back.stop_on_dropout && back.name == "Take");
    // Off is left out, so an engine without the capability reads the argument.
    o.stop_on_dropout = false;
    CHECK(format_bounce_argument(o).find("stop_on_dropout") == std::string::npos);
    CHECK(!parse_bounce_argument("mode=realtime stop_on_dropout=0", back, why));
    CHECK(!parse_bounce_argument("mode=offline stop_on_dropout=1", back, why));

    // The new state travels; one past it is refused.
    EngineEvent e;
    e.kind = EventKind::Bounce;
    e.flags = static_cast<uint32_t>(BounceState::FinishedWithDropouts);
    e.text = "Bounced Files/A.wav\ndropouts=1 dropout_at=10 dropout_kind=1";
    std::string bytes, error;
    wire::encode(e, bytes);
    EngineEvent got;
    CHECK(wire::decode(bytes, got, error) && got.flags == e.flags && got.text == e.text);
    e.flags = kLastBounceState + 1;
    bytes.clear();
    wire::encode(e, bytes);
    CHECK(!wire::decode(bytes, got, error));
    return 0;
}

// Runs one mix.bounce on a fake with or without the capability and returns
// the Bounce event that ends it (kind Notice when the command was refused).
EngineEvent fake_bounce(bool announced, const char* arg, uint32_t count,
                        std::vector<BounceDropout> at, std::string& refusal) {
    using sonora::api::testing::FakeEngine;
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    if (announced) cfg.capabilities.push_back(kCapabilityBounceDropouts);
    FakeEngine e(cfg);
    std::string error;
    EngineEvent end;
    end.kind = EventKind::Notice;
    if (!e.connect(error)) return end;
    e.set_bounce_dropouts(count, std::move(at));
    CommandRequest r;
    r.command = "mix.bounce";
    r.argument = arg;
    const uint64_t seq = e.send(r);
    Inbox in;
    e.poll(in);
    for (const CommandReply& c : in.replies) {
        if (c.seq == seq && c.result != sonora::DispatchResult::Ok) {
            refusal = c.message;
            return end;
        }
    }
    in = Inbox{};
    e.poll(in);
    for (const EngineEvent& ev : in.events) {
        if (ev.kind == EventKind::Bounce && ev.flags != static_cast<uint32_t>(BounceState::Running)) {
            end = ev;
        }
    }
    return end;
}

int fake_gates_on_the_capability() {
    std::string refusal;
    EngineEvent ev = fake_bounce(false, "mode=realtime stop_on_dropout=1", 0, {}, refusal);
    CHECK(ev.kind == EventKind::Notice && refusal.find("unknown word \"stop_on_dropout\"") !=
                                            std::string::npos);
    // Without the capability: Done and one line, as protocol 108 sent it.
    ev = fake_bounce(false, "mode=realtime", 1, {{10, BounceDropoutKind::Disk}}, refusal);
    CHECK(ev.flags == static_cast<uint32_t>(BounceState::Done) &&
          ev.text == "Bounced Files/Bounce_01.wav");

    BounceReport rep;
    std::string why;
    ev = fake_bounce(true, "mode=realtime", 0, {}, refusal);
    CHECK(ev.flags == static_cast<uint32_t>(BounceState::Done));
    CHECK(parse_bounce_report(ev.text, rep, why) && rep.line == "Bounced Files/Bounce_01.wav" &&
          rep.absolute_path == "/fake/Sessions/Untitled/Bounced Files/Bounce_01.wav");

    ev = fake_bounce(true, "mode=realtime", 1, {{4096, BounceDropoutKind::AudioDevice}}, refusal);
    CHECK(ev.flags == static_cast<uint32_t>(BounceState::FinishedWithDropouts) && ev.insert != 0);
    CHECK(parse_bounce_report(ev.text, rep, why) && rep.dropout_count == 1 &&
          rep.dropouts[0].frame == 4096 && rep.dropouts[0].kind == BounceDropoutKind::AudioDevice);

    ev = fake_bounce(true, "mode=realtime stop_on_dropout=1", 1,
                     {{4096, BounceDropoutKind::Plugin}}, refusal);
    CHECK(ev.flags == static_cast<uint32_t>(BounceState::Failed));
    CHECK(parse_bounce_report(ev.text, rep, why) && rep.dropouts.size() == 1 &&
          rep.absolute_path.empty());
    return 0;
}

}  // namespace

int main() {
    if (report_round_trip() || report_cap() || report_refusals() || finish_policy() ||
        the_measure_travels() ||
        argument_and_state() || fake_gates_on_the_capability()) {
        return 1;
    }
    std::printf("bounce_report_wire: all passed\n");
    return 0;
}
