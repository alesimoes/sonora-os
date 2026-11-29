// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0012, amendment of 2026-11-29, with a plug-in host process killed in
// the middle of a chain edit's bridge. The test thread runs the blocks, so
// it stops between the swap plan's first callback and its second, kills a
// host there (SIGKILL, as a crash is), waits for the process to be dead and
// runs on.
//
//   old   the replaced host dies in an edit's bridge: the new chain is
//         heard with no block below level and no click; the dead host is
//         not started again.
//   tail  the last insert is removed and its host dies while it is played
//         out: the dry signal is heard with no block below level and no
//         click; no host is left and none is started.
//   new   the new host dies in the bridge: the replaced one is heard while
//         the bridge lasts, the new one is started again and the chain is
//         heard again. (Misses charged once a bridge is spent: plugin_client,
//         a_host_that_dies_in_a_bridge_stalls_nothing.)
//
// In all three the control thread answers a request sent after the kill
// (it waits for no host), and the transport stays rolling.
#include <signal.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "chain_edit_rig.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

namespace model = sonora::model;
using chain_edit::Args;
using chain_edit::running;
using heard::Player;
using mix_move::Rig;

// The plug-in hosts: this process's children, whichever thread forked them.
std::vector<pid_t> hosts() {
    std::vector<pid_t> out;
    std::error_code ec;
    for (const auto& task : mix_move::fs::directory_iterator("/proc/self/task", ec)) {
        std::ifstream f(task.path() / "children");
        pid_t p;
        while (f >> p) {
            // Not one already dead and waiting to be reaped.
            std::ifstream stat("/proc/" + std::to_string(p) + "/stat");
            std::string line;
            std::getline(stat, line);
            const auto paren = line.rfind(')');
            if (paren != std::string::npos && paren + 2 < line.size() && line[paren + 2] != 'Z') out.push_back(p);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool has(const std::vector<pid_t>& v, pid_t p) { return std::find(v.begin(), v.end(), p) != v.end(); }

// SIGKILL, then until the kernel shows the process dead: a state, not a time.
bool kill_and_wait(pid_t p) {
    if (::kill(p, SIGKILL) != 0) return false;
    for (int i = 0; i < 100000; ++i) {
        if (!has(hosts(), p)) return true;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return false;
}

// The playing plan's chain node of the only track; the test thread runs the
// blocks, so between two of them the plan it reads is the one last played.
const sonora::PlanNode* chain_node(Rig& rig) {
    const sonora::PlaybackPlan* p = rig.session.plans().current();
    if (p == nullptr) return nullptr;
    for (uint32_t i = 0; i < p->node_count; ++i) {
        if (p->nodes[i].kind == sonora::NodeKind::InsertChain) return &p->nodes[i];
    }
    return nullptr;
}

bool bridging(Rig& rig) {
    const sonora::PlanNode* n = chain_node(rig);
    return n != nullptr && n->prev_channel_slot != sonora::kNoChannelSlot;
}

struct Scene {
    Rig rig;
    Player play;
    chain_edit::Steps step;
    float loud = 0.25f * heard::kSourcePeak;
    float limit = 0.0f;
    model::Id first = 0;
    bool ok = false;

    Scene(const Args& a, const char* dir, model::Id& first_insert)
        : rig(chain_edit::temp(dir), 1, 16000,
              [&](model::Snapshot& s) {
                  first_insert = heard::add_gain_insert(s, 0, 1.0f, heard::kLinearGainPlugin);
              },
              0, chain_edit::hosted(a)),
          play(rig, true) {
        first = first_insert;
        if (!rig.ok || first == 0 || !chain_edit::up(rig, play) || !rig.roll()) return;
        if (play.until([&](Player& p) { return heard::peak(p.left) > loud; }, 2000) <= 0) return;
        chain_edit::Limit measured;
        if (!chain_edit::measure(play, step, measured)) return;
        limit = measured.value();
        ok = true;
    }

    // Blocks until the one just played was the first of a plan that names a
    // replaced channel: the bridge's first callback. False if none came.
    bool to_bridge(int& below, float& worst) {
        for (int n = 0; n < 4000; ++n) {
            if (!play.block()) return false;
            if (heard::peak(play.left) < loud) ++below;
            worst = std::max(worst, step(play.left));
            if (bridging(rig)) return true;
        }
        return false;
    }
    bool run(int blocks, int& below, float& worst) {
        for (int n = 0; n < blocks; ++n) {
            if (!play.block()) return false;
            if (heard::peak(play.left) < loud) ++below;
            worst = std::max(worst, step(play.left));
        }
        return true;
    }
};

int scenario_old(const Args& a) {
    mix_move::smooth_source() = true;
    model::Id first = 0;
    Scene s(a, "sonora_test_chain_edit_crash_old", first);
    CHECK(s.ok);
    const std::vector<pid_t> before = hosts();
    CHECK(before.size() == 1);
    const model::Id track = s.rig.start.edit->tracks[0]->id;
    const uint64_t seq = s.rig.submit(model::Operation{
        heard::gain_insert(track, s.rig.start.next_id, 1, 1.0f, heard::kLinearGainPlugin)});
    int below = 0;
    float worst = 0.0f;
    CHECK(s.to_bridge(below, worst));
    CHECK(kill_and_wait(before[0]));
    // The control thread waits for no host: a request sent now is answered
    // with no block run.
    CHECK(s.rig.sync());
    CHECK(s.run(300, below, worst));
    std::printf("  the replaced host killed in the bridge: %d blocks below level, largest step %g (limit %g)\n",
                below, worst, s.limit);
    CHECK(below == 0);
    CHECK(worst <= s.limit);
    const auto* reply = s.rig.find(seq);
    CHECK(reply != nullptr && reply->result == sonora::DispatchResult::Ok);
    CHECK((running(s.rig) & 3u) == 3u);
    const std::vector<pid_t> after = hosts();
    CHECK(after.size() == 1 && !has(after, before[0]));
    CHECK(s.rig.session.transport().state() == sonora::TransportState::Rolling);
    return 0;
}

int scenario_tail(const Args& a) {
    mix_move::smooth_source() = true;
    model::Id first = 0;
    Scene s(a, "sonora_test_chain_edit_crash_tail", first);
    CHECK(s.ok);
    const std::vector<pid_t> before = hosts();
    CHECK(before.size() == 1);
    const uint64_t seq = s.rig.submit(model::Operation{model::RemoveInsert{first}});
    int below = 0;
    float worst = 0.0f;
    CHECK(s.to_bridge(below, worst));
    CHECK(chain_node(s.rig)->channel_slot == sonora::kNoChannelSlot);
    CHECK(kill_and_wait(before[0]));
    CHECK(s.rig.sync());
    CHECK(s.run(300, below, worst));
    std::printf("  the host killed while played out: %d blocks below level, largest step %g (limit %g)\n",
                below, worst, s.limit);
    CHECK(below == 0);
    CHECK(worst <= s.limit);
    const auto* reply = s.rig.find(seq);
    CHECK(reply != nullptr && reply->result == sonora::DispatchResult::Ok);
    CHECK(running(s.rig) == 0);
    CHECK(chain_node(s.rig) == nullptr);
    CHECK(hosts().empty());
    CHECK(s.rig.session.transport().state() == sonora::TransportState::Rolling);
    return 0;
}

int scenario_new(const Args& a) {
    mix_move::smooth_source() = true;
    model::Id first = 0;
    Scene s(a, "sonora_test_chain_edit_crash_new", first);
    CHECK(s.ok);
    const std::vector<pid_t> before = hosts();
    CHECK(before.size() == 1);
    const model::Id track = s.rig.start.edit->tracks[0]->id;
    const uint64_t seq = s.rig.submit(model::Operation{
        heard::gain_insert(track, s.rig.start.next_id, 1, 1.0f, heard::kLinearGainPlugin)});
    int below = 0;
    float worst = 0.0f;
    CHECK(s.to_bridge(below, worst));
    CHECK(below == 0);
    std::vector<pid_t> fresh;
    for (const pid_t p : hosts())
        if (!has(before, p)) fresh.push_back(p);
    CHECK(fresh.size() == 1);
    const auto misses = [&] {
        const auto t = s.rig.engine->state().track(0);
        return t.inserts[0].misses + t.inserts[1].misses;
    };
    const uint32_t misses_before = misses();
    CHECK(kill_and_wait(fresh[0]));
    CHECK(s.rig.sync());
    // The replaced host goes on being heard while the bridge lasts, with no
    // miss charged (the amendment's rule for a bridged block), and the new
    // one is started again. Blocks below level until it answers are
    // ADR-0012 section 3's, a host that is not there: counted and printed,
    // not bounded here (how many depends on how long the process takes).
    bool restarting = false;
    pid_t again = 0;
    int below_after = 0;
    const int heard_again = s.play.until(
        [&](Player& p) {
            restarting = restarting ||
                         (s.rig.engine->state().track(0).inserts[1].flags & sonora::api::kInsertRestarting) != 0;
            for (const pid_t h : hosts())
                if (!has(before, h) && h != fresh[0]) again = h;
            const bool loud = heard::peak(p.left) > s.loud;
            if (!loud) ++below_after;
            return again != 0 && (running(s.rig) & 3u) == 3u && loud;
        },
        12000);
    std::printf("  the new host killed in the bridge: started again and heard after %d blocks, %d of them below "
                "level, %u misses in the state block%s\n",
                heard_again, below_after, misses() - misses_before, restarting ? ", Restarting seen" : "");
    CHECK(heard_again > 0);
    CHECK(again != 0);
    CHECK(s.rig.sync());
    const auto* reply = s.rig.find(seq);
    CHECK(reply != nullptr && reply->result == sonora::DispatchResult::Ok);
    CHECK(s.rig.session.transport().state() == sonora::TransportState::Rolling);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const Args a = chain_edit::parse(argc, argv);
    if (a.host.empty()) {
        std::fprintf(stderr, "usage: --host HOST --bundle BUNDLE --scenario old|tail|new\n");
        return 2;
    }
    std::printf("chain edit crash %s:\n", a.scenario.c_str());
    const int failed = a.scenario == "new" ? scenario_new(a) : a.scenario == "tail" ? scenario_tail(a) : scenario_old(a);
    if (failed != 0) return 1;
    std::printf("chain edit crash %s: ok\n", a.scenario.c_str());
    return 0;
}
