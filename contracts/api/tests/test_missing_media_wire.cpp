// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing media (ADR-0301, protocol 104): the standing MissingMedia event
// round-trips through the codec, an empty set clears, text this version does
// not write is refused by the decoder, and the fake engine holds the set for
// a client that attaches later and applies, logs and refuses RelinkSource as
// the engine does.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/missing_media.h"
#include "sonora/api/wire.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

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

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

MissingMedia kick_and_snare() {
    MissingMedia m;
    m.sources = {{4, "Audio Files/Kick_01.wav", "not found", 3},
                 {9, "Audio Files/Snare \xC3\xA9\tleft.wav", "not a WAV file", 1}};
    m.total = 2;
    return m;
}

bool through_wire(const EngineEvent& sent, EngineEvent& got, std::string& why) {
    std::string bytes;
    wire::encode(sent, bytes);
    return wire::decode(bytes, got, why);
}

void round_trip() {
    CHECK(static_cast<uint32_t>(EventKind::MissingMedia) == 16);
    CHECK(kProtocolVersion == 108);
    const MissingMedia sent = kick_and_snare();
    const EngineEvent e = to_event(sent);
    CHECK(e.kind == EventKind::MissingMedia && e.flags == 0 && e.frame == 2);
    EngineEvent got;
    std::string why;
    CHECK(through_wire(e, got, why));
    MissingMedia back;
    CHECK(from_event(got, back, why));
    // The tab in the second path survives: the path is the line's last field.
    CHECK(back == sent);
}

void empty_clears() {
    const EngineEvent e = to_event(MissingMedia{});
    CHECK(e.text.empty() && e.frame == 0);
    EngineEvent got;
    std::string why;
    CHECK(through_wire(e, got, why));
    MissingMedia back = kick_and_snare();
    CHECK(from_event(got, back, why));
    CHECK(back.sources.empty() && back.total == 0);
}

void a_list_too_long_counts_the_rest() {
    MissingMedia m;
    for (uint64_t id = 1; id <= 40; ++id) {
        m.sources.push_back({id, "Audio Files/" + std::string(4000, 'k') + ".wav", "not found", 1});
    }
    m.total = m.sources.size();
    const EngineEvent e = to_event(m);
    CHECK(e.text.size() <= wire::kMaxText);
    CHECK(e.frame == 40);
    EngineEvent got;
    std::string why;
    CHECK(through_wire(e, got, why));
    MissingMedia back;
    CHECK(from_event(got, back, why));
    CHECK(back.total == 40 && !back.sources.empty() && back.sources.size() < 40);
}

void refusals() {
    const auto refused = [](const std::string& text, uint64_t frame, uint32_t flags,
                            const char* says) {
        EngineEvent e;
        e.kind = EventKind::MissingMedia;
        e.text = text;
        e.frame = frame;
        e.flags = flags;
        std::string bytes, why;
        wire::encode(e, bytes);
        EngineEvent got;
        return !wire::decode(bytes, got, why) && mentions(why, says);
    };
    CHECK(refused("4\t1\tnot found\tAudio Files/a.wav\n", 1, 1, "flags"));
    CHECK(refused("4\t1\tnot found\n", 1, 0, "field missing"));
    CHECK(refused("x\t1\tnot found\ta.wav\n", 1, 0, "do not parse"));
    CHECK(refused("4\t-1\tnot found\ta.wav\n", 1, 0, "do not parse"));
    CHECK(refused("0\t1\tnot found\ta.wav\n", 1, 0, "id 0"));
    CHECK(refused("4\t1\tnot found\t\n", 1, 0, "no path"));
    CHECK(refused("4\t1\tnot found\t/home/a.wav\n", 1, 0, "absolute"));
    CHECK(refused("4\t1\tnot\x01" "found\ta.wav\n", 1, 0, "control byte"));
    CHECK(refused("4\t1\tnot found\ta.wav", 1, 0, "last line"));
    CHECK(refused("9\t1\tr\ta.wav\n4\t1\tr\tb.wav\n", 2, 0, "out of order"));
    CHECK(refused("4\t1\tr\ta.wav\n4\t1\tr\tb.wav\n", 2, 0, "listed twice"));
    CHECK(refused("4\t1\tr\ta.wav\n9\t1\tr\tb.wav\n", 1, 0, "fewer than it lists"));
    MissingMedia out;
    std::string why;
    EngineEvent notice;
    CHECK(!from_event(notice, out, why) && mentions(why, "not a missing media event"));
}

// A kind past the last this version defines is refused by the decoder, so
// an older peer could not take MissingMedia mid-session: Hello refuses it
// first (test_wire's version check).
void an_older_kind_list_refuses_it() {
    EngineEvent e;
    e.kind = static_cast<EventKind>(static_cast<uint32_t>(EventKind::MissingMedia) + 1);
    std::string bytes, why;
    wire::encode(e, bytes);
    EngineEvent got;
    CHECK(!wire::decode(bytes, got, why));
}

struct Rig {
    FakeEngine engine;
    Inbox in;

    Rig() {
        std::string error;
        CHECK(engine.connect(error));
    }

    CommandReply reply_to(uint64_t seq) {
        engine.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }

    CommandReply command(const char* id, int32_t target = -1) {
        CommandRequest r;
        r.command = id;
        r.target = target;
        return reply_to(engine.send(r));
    }

    CommandReply apply(const sonora::model::Operation& op) {
        ModelRequest m;
        m.action = ModelAction::Apply;
        std::string error;
        CHECK(sonora::model::encode_operation(op, m.op, error));
        return reply_to(engine.submit(m));
    }

    int missing_events() {
        int n = 0;
        for (const EngineEvent& e : in.events) n += e.kind == EventKind::MissingMedia ? 1 : 0;
        return n;
    }
};

void the_fake_holds_the_set() {
    Rig rig;
    rig.engine.poll(rig.in);
    CHECK(rig.missing_events() == 0);   // nothing missing, nothing said
    rig.in.clear();
    rig.engine.set_missing(kick_and_snare());
    rig.engine.poll(rig.in);
    CHECK(rig.missing_events() == 1);
    CHECK(rig.engine.missing() == kick_and_snare());

    // A client that attaches later is sent the set that stands.
    std::string error;
    rig.in.clear();
    CHECK(rig.engine.connect(error));
    rig.engine.poll(rig.in);
    CHECK(rig.missing_events() == 1);

    // Cleared: the empty set is said, and a later attach hears nothing.
    rig.in.clear();
    rig.engine.set_missing(MissingMedia{});
    rig.engine.poll(rig.in);
    CHECK(rig.missing_events() == 1 && rig.in.events.back().text.empty());
    rig.in.clear();
    CHECK(rig.engine.connect(error));
    rig.engine.poll(rig.in);
    CHECK(rig.missing_events() == 0);
}

void the_fake_relinks() {
    Rig rig;
    sonora::model::AddSource add;
    add.source.id = rig.engine.document().next_id;
    add.source.path = "Audio Files/Kick_01.wav";
    add.source.length = 48000;
    add.source.kind = sonora::model::SourceKind::Imported;
    CHECK(rig.apply(add).result == DispatchResult::Ok);
    const sonora::model::Id id = add.source.id;

    const sonora::model::RelinkSource relink{id, "Audio Files/Found/Kick_01.wav"};
    CHECK(rig.apply(relink).result == DispatchResult::Ok);
    CHECK(rig.engine.relink_log().size() == 1);
    CHECK(rig.engine.relink_log().back().first == id &&
          rig.engine.relink_log().back().second == relink.path);

    // Refused while a take records, with the engine's words; nothing logged.
    CHECK(rig.command("track.toggle_arm", 0).result == DispatchResult::Ok);
    CHECK(rig.command("transport.record", 0).result == DispatchResult::Ok);
    const CommandReply r = rig.apply(sonora::model::RelinkSource{id, "Audio Files/Kick_01.wav"});
    CHECK(r.result != DispatchResult::Ok &&
          mentions(r.message, missing_media_relink_recording().c_str()));
    CHECK(rig.engine.relink_log().size() == 1);
    CHECK(rig.command("transport.stop", 0).result == DispatchResult::Ok);
}

}  // namespace

int main() {
    round_trip();
    empty_clears();
    a_list_too_long_counts_the_rest();
    refusals();
    an_older_kind_list_refuses_it();
    the_fake_holds_the_set();
    the_fake_relinks();
    if (failures != 0) {
        std::fprintf(stderr, "api_missing_media: %d failed\n", failures);
        return 1;
    }
    std::printf("api_missing_media: passed\n");
    return 0;
}
