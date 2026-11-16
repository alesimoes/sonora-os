// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop preview on the wire (ADR-0260, protocol 88): the start argument
// and the LoopPreviewEnded event round-trip, what this version does not
// write is refused, and FakeEngine keeps the engine's rules: no preview
// over a take, none of a file that does not decode or of one past the
// preallocated 60 s once stretched, and every end announced.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/api/loop_preview.h"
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

void commands() {
    // 88 introduced the loop preview; later versions keep it.
    CHECK(kProtocolVersion >= 88);
    const sonora::CommandSpec* start = sonora::find_command(kCommandStartLoopPreview);
    CHECK(start != nullptr && start->takes_argument && sonora::is_engine_command(start->id));
    const sonora::CommandSpec* stop = sonora::find_command(kCommandStopLoopPreview);
    CHECK(stop != nullptr && !stop->takes_argument && sonora::is_engine_command(stop->id));
    // The default engine set stays what engine/control installs: the two
    // come only beside the capability.
    for (const std::string& id : FakeEngine::engine_commands()) CHECK(id.rfind("loop.preview", 0) != 0);
}

void argument_round_trip() {
    LoopPreviewRequest q;
    q.path = "/home/op/Loops/Drums 120\xc3\xa9.wav";  // spaces and UTF-8 pass
    q.gain_milli = 707;
    q.ratio_micro = 1083333;
    std::string bytes, error;
    wire::encode(start_loop_preview_request(q), bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.command == kCommandStartLoopPreview && back.target < 0);
    LoopPreviewRequest parsed;
    CHECK(parse_loop_preview_argument(back.argument, parsed, error));
    CHECK(parsed == q);
    CHECK(stop_loop_preview_request().command == kCommandStopLoopPreview);
}

void argument_refusals() {
    LoopPreviewRequest out;
    std::string why;
    const char* const bad[] = {
        "",
        "1000\t1000000",                      // no path field
        "1000\t1000000\t",                    // empty path
        "1000\t1000000\trelative.wav",        // not absolute
        "1000\t1000000\t/a\nb.wav",           // control byte
        "4001\t1000000\t/a.wav",              // gain past 4x
        "-1\t1000000\t/a.wav",                // sign
        "1.0\t1000000\t/a.wav",               // a decimal point, any locale's
        "1000\t249999\t/a.wav",               // ratio under a quarter
        "1000\t4000001\t/a.wav",              // ratio past four times
        "1000\t99999999999\t/a.wav",          // overflow
    };
    for (const char* arg : bad) {
        why.clear();
        CHECK(!parse_loop_preview_argument(arg, out, why) && !why.empty());
    }
    CHECK(!parse_loop_preview_argument(std::string("1000\t1000000\t/") + std::string(kLoopPreviewMaxPath, 'a'),
                                       out, why));
    // A tab inside the path would read as a field: refused, not split.
    CHECK(!parse_loop_preview_argument("0\t250000\t/a\tb.wav", out, why));
    CHECK(parse_loop_preview_argument("0\t250000\t/a b.wav", out, why) && out.path == "/a b.wav" &&
          out.gain_milli == 0 && out.ratio_micro == 250000);
}

void event_round_trip() {
    LoopPreviewEnded ended;
    ended.why = LoopPreviewEnd::Recording;
    ended.path = "/loops/a.wav";
    std::string bytes, why;
    wire::encode(to_event(ended), bytes);
    EngineEvent e;
    CHECK(wire::decode(bytes, e, why));
    LoopPreviewEnded back;
    CHECK(from_event(e, back, why) && back.why == LoopPreviewEnd::Recording && back.path == ended.path);

    // A reason this version does not define, or no file, is refused by the
    // decoder rather than shown half.
    EngineEvent odd = to_event(ended);
    odd.flags = kLastLoopPreviewEnd + 1;
    wire::encode(odd, bytes);
    CHECK(!wire::decode(bytes, e, why) && mentions(why, "does not define"));
    odd = to_event(ended);
    odd.text.clear();
    wire::encode(odd, bytes);
    CHECK(!wire::decode(bytes, e, why));
    EngineEvent other;
    other.kind = EventKind::Notice;
    CHECK(!from_event(other, back, why));
}

struct Rig {
    FakeEngine e{config()};
    Inbox in;
    std::string error;

    static FakeEngine::Config config() {
        FakeEngine::Config c;
        c.tracks = 2;
        c.capabilities = {kCapabilityLoopPreview};
        return c;
    }

    Rig() {
        CHECK(e.connect(error));
        e.add_loop_file("/loops/bar.wav", 2);
        e.add_loop_file("/loops/long.wav", 45);
        e.add_loop_file("/loops/past.wav", 61);
    }

    CommandReply send(const CommandRequest& r) {
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }

    CommandReply start(const char* path, uint32_t ratio = kLoopPreviewUnityRatio) {
        LoopPreviewRequest q;
        q.path = path;
        q.ratio_micro = ratio;
        return send(start_loop_preview_request(q));
    }

    CommandReply run(const char* id, int32_t target = -1) {
        CommandRequest r;
        r.command = id;
        r.target = target;
        return send(r);
    }

    std::vector<LoopPreviewEnded> ends() const {
        std::vector<LoopPreviewEnded> out;
        for (const EngineEvent& ev : in.events) {
            LoopPreviewEnded x;
            std::string why;
            if (ev.kind == EventKind::LoopPreviewEnded && from_event(ev, x, why)) out.push_back(x);
        }
        return out;
    }
};

void fake_plays_and_ends() {
    Rig r;
    const std::vector<std::string>& impl = r.e.hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), kCommandStartLoopPreview) != impl.end());
    // Stop with nothing playing is Ok and says nothing.
    CHECK(r.run(kCommandStopLoopPreview).result == DispatchResult::Ok && r.ends().empty());

    CHECK(r.start("/loops/bar.wav").result == DispatchResult::Ok);
    CHECK(r.e.loop_preview_playing() == "/loops/bar.wav");
    CHECK(r.start("/loops/long.wav").result == DispatchResult::Ok);
    std::vector<LoopPreviewEnded> ends = r.ends();
    CHECK(ends.size() == 1 && ends[0].why == LoopPreviewEnd::Replaced && ends[0].path == "/loops/bar.wav");

    CHECK(r.run(kCommandStopLoopPreview).result == DispatchResult::Ok);
    ends = r.ends();
    CHECK(ends.size() == 1 && ends[0].why == LoopPreviewEnd::Stopped && ends[0].path == "/loops/long.wav");
    CHECK(r.e.loop_preview_playing().empty());

    CHECK(r.start("/loops/bar.wav").result == DispatchResult::Ok);
    r.e.finish_loop_preview();
    r.in.clear();
    r.e.poll(r.in);
    ends = r.ends();
    CHECK(ends.size() == 1 && ends[0].why == LoopPreviewEnd::Finished);
}

void fake_refuses_what_the_engine_refuses() {
    Rig r;
    // Not decodable: the reply says which file and why.
    CommandReply c = r.start("/loops/missing.wav");
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "/loops/missing.wav"));
    // 61 s does not fit the 60 s buffer; 45 s at 0.7x is 65 s and does not
    // either; at 1.5x it is 30 s and does.
    c = r.start("/loops/past.wav");
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "61 s") && mentions(c.message, "60 s"));
    c = r.start("/loops/long.wav", 700000);
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "65 s"));
    CHECK(r.start("/loops/past.wav", 1500000).result == DispatchResult::Ok);
    CHECK(r.run(kCommandStopLoopPreview).result == DispatchResult::Ok);
    // A malformed argument is refused before any file is looked at.
    CommandRequest bad = stop_loop_preview_request();
    bad.command = kCommandStartLoopPreview;
    bad.argument = "loud\t1000000\t/loops/bar.wav";
    CHECK(r.send(bad).result == DispatchResult::Failed);
    CHECK(r.e.loop_preview_playing().empty());
}

void fake_never_previews_over_a_take() {
    Rig r;
    CHECK(r.run("track.toggle_arm", 0).result == DispatchResult::Ok);
    CHECK(r.start("/loops/bar.wav").result == DispatchResult::Ok);
    // The take starts: the preview stops in the same turn, said why.
    CHECK(r.run("transport.record").result == DispatchResult::Ok);
    std::vector<LoopPreviewEnded> ends = r.ends();
    CHECK(ends.size() == 1 && ends[0].why == LoopPreviewEnd::Recording);
    CHECK(r.e.loop_preview_playing().empty());
    // While it records, a start is refused with the shared words.
    const CommandReply c = r.start("/loops/bar.wav");
    CHECK(c.result == DispatchResult::Failed && c.message == loop_preview_recording_refusal());
    CHECK(r.e.loop_preview_playing().empty());
}

void absent_without_the_capability() {
    FakeEngine e;
    std::string error;
    CHECK(e.connect(error));
    LoopPreviewRequest q;
    q.path = "/loops/bar.wav";
    const uint64_t seq = e.send(start_loop_preview_request(q));
    Inbox in;
    e.poll(in);
    bool refused = false;
    for (const CommandReply& c : in.replies)
        refused = refused || (c.seq == seq && c.result == DispatchResult::NotImplemented);
    CHECK(refused);
}

}  // namespace

int main() {
    commands();
    argument_round_trip();
    argument_refusals();
    event_round_trip();
    fake_plays_and_ends();
    fake_refuses_what_the_engine_refuses();
    fake_never_previews_over_a_take();
    absent_without_the_capability();
    if (failures == 0) std::printf("api_loop_preview: all passed\n");
    return failures == 0 ? 0 : 1;
}
