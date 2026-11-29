// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0012, amendment of 2026-11-29, on real plug-in hosts: a chain rebuilt
// by an edit while it plays is bridged from the old host to the new one.
//
//   bridge  an insert added, moved, switched off and on, and removed with
//           another left: no block of the track's output falls below level
//           (there were one or two silent ones per edit), and no step
//           between neighbouring samples is larger than the signal's own
//           plus what a one-block crossfade adds (a click is).
//   stress  inserts added and removed as fast as their hosts come up while
//           blocks run on another thread: the callback reads the replaced
//           channel through its plan while the control thread reclaims
//           plans and retires hosts. It must end rolling, with every edit
//           answered; a slot retired under a callback is a crash here.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "heard_rig.h"
#include "sonora/api/state_block.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

namespace model = sonora::model;
using heard::Player;
using mix_move::Rig;

struct Args {
    std::string host, scenario;
    std::vector<std::string> bundles;
};

mix_move::fs::path temp(const char* name) {
    const auto d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

sonora::EngineControlServer::Options hosted(const Args& a) {
    sonora::EngineControlServer::Options opts;
    opts.plugin_host = a.host;
    opts.plugin_bundles = a.bundles;
    opts.plugin_scan_at_start = false;
    return opts;
}

uint32_t running(Rig& rig) {
    const auto t = rig.engine->state().track(0);
    uint32_t mask = 0;
    for (uint32_t s = 0; s < sonora::api::kInsertSlots; ++s) {
        if ((t.inserts[s].flags & sonora::api::kInsertRunning) != 0) mask |= 1u << s;
    }
    return mask;
}

bool up(Rig& rig, Player& play) {
    return play.until(
               [&](Player&) {
                   return running(rig) != 0 && rig.engine->state().track(0).latency_frames != 0;
               },
               8000) > 0;
}

int scenario_bridge(const Args& a) {
    // A sine, and the test plug-in with no delay line of its own (one with
    // look-ahead starts on its own silence, which is its step, not ours).
    mix_move::smooth_source() = true;
    const char* const plugin = heard::kLinearGainPlugin;
    model::Id first = 0;
    // 80 s of source at the quantum's pace.
    Rig rig(temp("sonora_test_chain_edit_bridge"), 1, 16000,
            [&](model::Snapshot& s) { first = heard::add_gain_insert(s, 0, 1.0f, plugin); }, 0,
            hosted(a));
    CHECK(rig.ok && first != 0);
    Player play(rig, true);
    CHECK(up(rig, play));
    CHECK(rig.roll());
    const float loud = 0.25f * heard::kSourcePeak;
    CHECK(play.until([&](Player& p) { return heard::peak(p.left) > loud; }, 2000) > 0);

    // The largest step between neighbouring samples, across block edges
    // too. The source's own largest step, read over a second of the chain
    // playing undisturbed, is the limit: a splice that clicks is a step the
    // signal does not make.
    float before = 0.0f;
    bool have_before = false;
    const auto step = [&](const std::vector<float>& block) {
        float worst = 0.0f;
        for (const float x : block) {
            if (have_before) worst = std::max(worst, std::fabs(x - before));
            before = x;
            have_before = true;
        }
        return worst;
    };
    float own = 0.0f, level = 0.0f;
    for (int n = 0; n < 375; ++n) {
        CHECK(play.block());
        own = std::max(own, step(play.left));
        level = std::max(level, heard::peak(play.left));
    }
    // A crossfade across one block between two streams anywhere in the
    // signal's range adds at most 2 x level / block to a step; a tenth more
    // for rounding. A hard splice is a step of the order of the level.
    const float limit = own + 1.1f * 2.0f * level / static_cast<float>(mix_move::kQuantum);
    std::printf("  the signal's own largest step %g, the limit %g\n", own, limit);
    CHECK(own > 0.0f);

    const model::Id track = rig.start.edit->tracks[0]->id;
    const model::Id second = rig.start.next_id;
    // The blocks below level from the request until 0.8 s after its reply:
    // the new host, the plan that swaps to it, the one that lets the old
    // host go, and that host's retirement are all inside.
    float worst = 0.0f;
    const auto edit = [&](const char* what, const model::Operation& op, int& below) {
        below = 0;
        worst = 0.0f;
        const uint64_t seq = rig.submit(op);
        bool replied = false;
        int after = 0;
        for (int n = 0; n < 4000 && after < 300; ++n) {
            if (!play.block()) return false;
            if (heard::peak(play.left) < loud) ++below;
            worst = std::max(worst, step(play.left));
            if (!replied) {
                const auto* r = rig.find(seq);
                if (r != nullptr && r->result != sonora::DispatchResult::Ok) return false;
                replied = r != nullptr;
            } else {
                ++after;
            }
        }
        std::printf("  %s: %d blocks below level, largest step %g\n", what, below, worst);
        return replied;
    };
    int below = 0;
    CHECK(edit("add a second insert", model::Operation{heard::gain_insert(track, second, 1, 1.0f, plugin)},
               below));
    CHECK(below == 0);
    CHECK(worst <= limit);
    CHECK((running(rig) & 3u) == 3u);
    CHECK(edit("move the first after it", model::Operation{model::MoveInsert{first, track, 4}}, below));
    CHECK(below == 0);
    CHECK(worst <= limit);
    CHECK(edit("switch one off", model::Operation{model::SetInsertActive{second, false}}, below));
    CHECK(below == 0);
    CHECK(worst <= limit);
    CHECK(edit("switch it on", model::Operation{model::SetInsertActive{second, true}}, below));
    CHECK(below == 0);
    CHECK(worst <= limit);
    CHECK(edit("remove one", model::Operation{model::RemoveInsert{second}}, below));
    CHECK(below == 0);
    CHECK(worst <= limit);
    CHECK(rig.session.transport().state() == sonora::TransportState::Rolling);
    CHECK(rig.session.playback_misses() == 0);
    return 0;
}

int scenario_stress(const Args& a) {
    model::Id first = 0;
    Rig rig(temp("sonora_test_chain_edit_stress"), 1, 16000,
            [&](model::Snapshot& s) { first = heard::add_gain_insert(s, 0, 0.0f); }, 0, hosted(a));
    CHECK(rig.ok && first != 0);
    {
        Player play(rig, true);
        CHECK(up(rig, play));
        CHECK(rig.roll());
    }
    // Blocks at the quantum's pace on their own thread from here on.
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        Player play(rig, true);
        while (!stop.load()) play.block();
    });
    const model::Id track = rig.start.edit->tracks[0]->id;
    model::Id next = rig.start.next_id;
    // Progress-bounded: a host that never comes up is a failure, not a wait.
    const auto until_slot_b = [&](bool want) {
        for (int i = 0; i < 100000; ++i) {
            if (((running(rig) & 2u) != 0) == want) return true;
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        return false;
    };
    bool ok = true;
    int cycles = 0;
    for (; ok && cycles < 24; ++cycles) {
        const model::Id id = next++;
        ok = rig.apply(model::Operation{heard::gain_insert(track, id, 1, 0.0f)}) && until_slot_b(true);
        // Removed at once on odd turns, while the swap plan's bridge and
        // the plan after it are still in flight.
        if (ok && cycles % 2 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(3));
        ok = ok && rig.apply(model::Operation{model::RemoveInsert{id}}) && until_slot_b(false);
    }
    ok = ok && rig.sync();
    stop.store(true);
    audio.join();
    std::printf("  %d add and remove cycles while blocks ran\n", cycles);
    CHECK(ok);
    CHECK((running(rig) & 1u) != 0);
    CHECK(rig.session.transport().state() == sonora::TransportState::Rolling);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Args a;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--host") == 0) a.host = argv[i + 1];
        else if (std::strcmp(argv[i], "--bundle") == 0) a.bundles.push_back(argv[i + 1]);
        else if (std::strcmp(argv[i], "--scenario") == 0) a.scenario = argv[i + 1];
    }
    if (a.host.empty()) {
        std::fprintf(stderr, "usage: --host HOST --bundle BUNDLE --scenario bridge|stress\n");
        return 2;
    }
    std::printf("chain edit %s:\n", a.scenario.c_str());
    const int failed = a.scenario == "stress" ? scenario_stress(a) : scenario_bridge(a);
    if (failed != 0) return 1;
    std::printf("chain edit %s: ok\n", a.scenario.c_str());
    return 0;
}
