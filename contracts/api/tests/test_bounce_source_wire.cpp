// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0263 on the wire: source=, each=, file=mp3 and vbr= round-trip, every
// refusal has a reason, mix.stems keeps its own words, and the fake engine
// renders a source only when it announces the capability.
#include <algorithm>
#include <cstdio>
#include <string>

#include "sonora/api/bounce.h"
#include "sonora/api/stems.h"
#include "sonora/api/fake_engine.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace sonora::api;

namespace {

bool refused(const std::string& arg, const char* part) {
    BounceOptions o;
    std::string why;
    if (parse_bounce_argument(arg, o, why)) return false;
    return why.find(part) != std::string::npos;
}

int sources_round_trip() {
    BounceOptions o;
    o.source.kind = BounceSourceKind::Tracks;
    o.source.ids = {3, 1, 7};
    o.each = true;
    o.name = "Takes; v=2";
    BounceOptions back;
    std::string why;
    const std::string arg = format_bounce_argument(o);
    CHECK(arg.find("source=tracks:3,1,7 each=1") != std::string::npos);
    CHECK(parse_bounce_argument(arg, back, why));
    CHECK(back.source.kind == BounceSourceKind::Tracks && back.each);
    CHECK(back.source.ids == (std::vector<uint64_t>{3, 1, 7}) && back.name == "Takes; v=2");

    o = BounceOptions{};
    o.source.kind = BounceSourceKind::Output;
    o.source.ids = {0};  // the master, by id
    CHECK(parse_bounce_argument(format_bounce_argument(o), back, why));
    CHECK(back.source.kind == BounceSourceKind::Output && back.source.ids.size() == 1 &&
          back.source.ids[0] == 0 && !back.each);

    // Main is left out, so an older engine reads the argument unchanged.
    const std::string plain = format_bounce_argument(BounceOptions{});
    CHECK(plain.find("source=") == std::string::npos && plain.find("each=") == std::string::npos);
    CHECK(parse_bounce_argument("source=main start=0 end=0", back, why));
    CHECK(back.source.kind == BounceSourceKind::Main && back.source.ids.empty());
    return 0;
}

int mp3_round_trips() {
    BounceOptions o;
    o.file = BounceFile::Mp3;
    o.bitrate_kbps = 256;
    BounceOptions back;
    std::string why;
    CHECK(parse_bounce_argument(format_bounce_argument(o), back, why));
    CHECK(back.file == BounceFile::Mp3 && back.bitrate_kbps == 256 && back.vbr == kBounceNoVbr);
    CHECK(bounce_file_is_lossy(BounceFile::Mp3));
    CHECK(std::string(bounce_file_word(BounceFile::Mp3)) == "mp3");

    o.bitrate_kbps = 0;
    o.vbr = 2;
    CHECK(parse_bounce_argument(format_bounce_argument(o), back, why));
    CHECK(back.vbr == 2 && back.bitrate_kbps == 0);
    // No bitrate and no vbr: the engine encodes at kBounceMp3DefaultKbps.
    CHECK(parse_bounce_argument("file=mp3", back, why) && back.bitrate_kbps == 0 &&
          back.vbr == kBounceNoVbr && kBounceMp3DefaultKbps == 320);
    for (const char* kbps : {"320", "192"}) {
        CHECK(parse_bounce_argument(std::string("file=mp3 bitrate=") + kbps, back, why));
    }
    CHECK(parse_bounce_argument("file=mp3 vbr=0", back, why) && back.vbr == 0);
    return 0;
}

int refusals() {
    CHECK(refused("file=mp3 bitrate=128", "320, 256 or 192"));
    CHECK(refused("file=mp3 bitrate=320 vbr=0", "not both"));
    CHECK(refused("file=mp3 vbr=1", "0 or 2"));
    CHECK(refused("file=mp3 rate=44100", "leave the rate out"));
    CHECK(refused("file=wav vbr=0", "vbr is for mp3"));
    CHECK(refused("file=opus vbr=2", "vbr is for mp3"));
    CHECK(refused("file=wav bitrate=320", "bitrate is for opus, ogg and mp3"));
    CHECK(refused("file=aac", "bwf, wav, aiff, flac, opus, ogg or mp3"));

    CHECK(refused("source=bus:1", "main, output:<id> or tracks:<id>"));
    CHECK(refused("source=tracks:", "list of track ids"));
    CHECK(refused("source=tracks", "list of track ids"));
    CHECK(refused("source=tracks:0", "list of track ids"));
    CHECK(refused("source=tracks:1,,2", "list of track ids"));
    CHECK(refused("source=tracks:-1", "list of track ids"));
    CHECK(refused("source=output:x", "list of output ids"));
    CHECK(refused("source=tracks:2,2", "twice"));
    CHECK(refused("source=output:4,5", "add each=1"));
    CHECK(refused("each=1", "each=1 needs source"));
    CHECK(refused("source=main each=1", "each=1 needs source"));
    CHECK(refused("source=tracks:1 each=2", "each is 1"));
    CHECK(refused("mode=realtime source=tracks:1,2 each=1", "offline only"));
    CHECK(refused("source=output:4,5 each=1 normalise=-14", "not normalised"));

    // A single-file source follows mix.bounce's rules: real time and
    // normalise stay open to it.
    BounceOptions o;
    std::string why;
    CHECK(parse_bounce_argument("mode=realtime source=output:4 normalise=-14", o, why));
    CHECK(parse_bounce_argument("source=output:4,5 each=1", o, why) && o.each);
    return 0;
}

// ADR-0315: tap=prefader round-trips, is left out when off, and is refused
// with anything but one track rendered offline into one file.
int pre_fader_words() {
    BounceOptions o;
    o.source.kind = BounceSourceKind::Tracks;
    o.source.ids = {12};
    o.pre_fader = true;
    o.format = BounceFormat::Float32;
    o.file = BounceFile::Wav;
    o.name = "Mix Balance 12";
    const std::string arg = format_bounce_argument(o);
    CHECK(arg.find(" tap=prefader") != std::string::npos);
    BounceOptions back;
    std::string why;
    CHECK(parse_bounce_argument(arg, back, why));
    CHECK(back.pre_fader && back.source.ids == (std::vector<uint64_t>{12}) && back.name == "Mix Balance 12");
    CHECK(format_bounce_argument(BounceOptions{}).find("tap") == std::string::npos);
    CHECK(std::string(kCapabilityBouncePreFader) == "mix.bounce.prefader");

    CHECK(refused("tap=postfader source=tracks:1", "tap is prefader"));
    CHECK(refused("tap=prefader", "one track"));
    CHECK(refused("tap=prefader source=output:0", "one track"));
    CHECK(refused("tap=prefader source=tracks:1,2", "one track"));
    CHECK(refused("tap=prefader source=tracks:1 each=1", "one track"));
    CHECK(refused("mode=realtime tap=prefader source=tracks:1", "offline"));
    CHECK(refused("tap=prefader source=tracks:1 normalise=-14", "not normalised"));
    StemsOptions st;
    CHECK(!parse_stems_argument("by=track tap=prefader", st, why));
    return 0;
}

// ADR-0389: before=<insert> round-trips, is left out at 0, and is refused with
// anything but the main mix rendered offline.
int before_insert_words() {
    BounceOptions o;
    o.before_insert = 41;
    o.file = BounceFile::Wav;
    o.format = BounceFormat::Float32;
    const std::string arg = format_bounce_argument(o);
    CHECK(arg.find(" before=41") != std::string::npos);
    BounceOptions back;
    std::string why;
    CHECK(parse_bounce_argument(arg, back, why) && back.before_insert == 41);
    CHECK(format_bounce_argument(BounceOptions{}).find("before") == std::string::npos);
    CHECK(std::string(kCapabilityBounceBeforeInsert) == "mix.bounce.before_insert");
    CHECK(refused("before=0", "insert id"));
    CHECK(refused("before=-3", "insert id"));
    CHECK(refused("before=master", "insert id"));
    CHECK(refused("before=41 source=tracks:1", "main mix"));
    CHECK(refused("before=41 mode=realtime", "offline"));
    CHECK(refused("before=41 normalise=-14", "not normalised"));
    return 0;
}

int stems_keep_their_words() {
    StemsOptions s;
    std::string why;
    CHECK(!parse_stems_argument("by=track source=tracks:1", s, why));
    CHECK(why.find("not source= or each=") != std::string::npos);
    CHECK(!parse_stems_argument("by=output source=output:1,2 each=1", s, why));
    CHECK(parse_stems_argument("by=track file=mp3 bitrate=192", s, why));
    CHECK(s.base.file == BounceFile::Mp3 && s.base.bitrate_kbps == 192);
    return 0;
}

int fake_engine_gates_on_the_capability() {
    using sonora::api::testing::FakeEngine;
    for (const bool announced : {false, true}) {
        FakeEngine::Config cfg;
        cfg.tracks = 2;
        // The fake's default announces it, as the engine does.
        if (!announced) {
            cfg.capabilities.erase(std::remove(cfg.capabilities.begin(), cfg.capabilities.end(),
                                               std::string(kCapabilityBounceSource)),
                                   cfg.capabilities.end());
        }
        FakeEngine e(cfg);
        std::string error;
        CHECK(e.connect(error));
        CommandRequest r;
        r.command = "mix.bounce";
        r.argument = "file=mp3 source=tracks:1,2 each=1 name=Takes";
        const uint64_t seq = e.send(r);
        Inbox in;
        e.poll(in);
        bool replied = false;
        for (const CommandReply& c : in.replies) {
            if (c.seq != seq) continue;
            replied = true;
            CHECK((c.result == sonora::DispatchResult::Ok) == announced);
            if (!announced) CHECK(c.message.find("unknown word \"source\"") != std::string::npos);
        }
        CHECK(replied);
        if (!announced) continue;
        // Done on the next poll: the stems folder and one file per track.
        in = Inbox{};
        e.poll(in);
        bool done = false;
        for (const EngineEvent& ev : in.events) {
            if (ev.kind == EventKind::Bounce &&
                ev.flags == static_cast<uint32_t>(BounceState::Done)) {
                done = ev.text == stems_folder("Takes") && ev.insert == 2;
            }
        }
        CHECK(done);
    }
    return 0;
}

}  // namespace

int main() {
    if (sources_round_trip() != 0) return 1;
    if (mp3_round_trips() != 0) return 1;
    if (refusals() != 0) return 1;
    if (pre_fader_words() != 0) return 1;
    if (before_insert_words() != 0) return 1;
    if (stems_keep_their_words() != 0) return 1;
    if (fake_engine_gates_on_the_capability() != 0) return 1;
    std::puts("bounce_source_wire: ok");
    return 0;
}
