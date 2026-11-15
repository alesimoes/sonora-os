// SPDX-License-Identifier: GPL-3.0-or-later
//
// Record Safe on the fake engine (ADR-0245), as the engine does it, so the
// interface tests meet the real refusals: track.toggle_arm on a safe track is
// refused by name and leaves it disarmed, track.arm_all arms every other
// track and passes the safe one by, and a track made safe while armed is
// disarmed. The command itself is the interface's: a document edit.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/command.h"
#include "sonora/model/op_codec.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

struct Rig {
    FakeEngine engine;
    Inbox in;

    explicit Rig(FakeEngine::Config cfg) : engine(std::move(cfg)) {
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

    // Track `index`'s Record Safe, set through the model path as the
    // interface's toggle sets it.
    bool make_safe(std::size_t index, bool safe) {
        const sonora::model::Snapshot& doc = engine.document();
        sonora::model::SetMix set{*doc.mix.find(doc.edit->tracks[index]->id)};
        set.mix.record_safe = safe;
        ModelRequest m;
        m.action = ModelAction::Apply;
        std::string error;
        if (!sonora::model::encode_operation(set, m.op, error)) return false;
        return reply_to(engine.submit(m)).result == DispatchResult::Ok;
    }

    bool armed(uint32_t track) {
        engine.publish();
        return engine.state().track(track).armed();
    }
};

void the_command_is_the_interfaces() {
    const sonora::CommandSpec* spec = sonora::find_command("track.toggle_record_safe");
    CHECK(spec != nullptr);
    if (spec == nullptr) return;
    CHECK(spec->target == sonora::CommandTarget::Track);
    CHECK(!sonora::is_engine_command("track.toggle_record_safe"));
}

void arming_a_safe_track() {
    FakeEngine::Config cfg;
    cfg.tracks = 3;
    Rig rig(cfg);
    CHECK(rig.engine.document().edit->tracks.size() >= 3);
    CHECK(rig.make_safe(0, true));

    const CommandReply r = rig.command("track.toggle_arm", 0);
    CHECK(r.result == DispatchResult::Failed);
    CHECK(r.message.find("is record-safe") != std::string::npos);
    CHECK(!rig.armed(0));
    CHECK(rig.command("track.toggle_arm", 1).result == DispatchResult::Ok && rig.armed(1));

    CHECK(rig.command("track.arm_all").result == DispatchResult::Ok);
    CHECK(!rig.armed(0) && rig.armed(1) && rig.armed(2));
    CHECK(rig.command("track.disarm_all").result == DispatchResult::Ok);

    // Safe off, the track arms again.
    CHECK(rig.make_safe(0, false));
    CHECK(rig.command("track.toggle_arm", 0).result == DispatchResult::Ok && rig.armed(0));
}

void made_safe_while_armed() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    Rig rig(cfg);
    CHECK(rig.command("track.arm_all").result == DispatchResult::Ok);
    CHECK(rig.armed(0) && rig.armed(1));
    CHECK(rig.make_safe(1, true));
    CHECK(rig.armed(0) && !rig.armed(1));
}

}  // namespace

int main() {
    the_command_is_the_interfaces();
    arming_a_safe_track();
    made_safe_while_armed();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("test_fake_record_safe: ok");
    return 0;
}
