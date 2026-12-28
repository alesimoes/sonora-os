// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0237, amendment of 2026-12-27, through the server on real plug-in
// hosts: a setting the plug-in reads only when activated, changed while the
// session plays, is heard (it was not until the session was opened again),
// its latency is compensated, and the change neither drops out nor clicks,
// although the new host starts on 100 frames of its own silence.
#include <algorithm>
#include <cstdio>
#include <string>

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
using heard::Player;
using mix_move::Rig;

// Its `latched` on: half level, 100 frames late, from activate() only.
constexpr const char* kLatched = "urn:sonora:test#latched";
constexpr uint32_t kLate = 100;

int run(const chain_edit::Args& a) {
    mix_move::smooth_source() = true;
    model::Id insert = 0;
    Rig rig(chain_edit::temp("sonora_test_plugin_reconfigure"), 1, 16000,
            [&](model::Snapshot& s) {
                model::AddInsert op = heard::gain_insert(s.edit->tracks[0]->id, s.next_id, 0, 0.0f, kLatched);
                op.params = {{"latched", 0.0f}};
                model::Snapshot after;
                std::string why;
                if (!model::apply(s, model::Operation{op}, after, why)) return;
                s = after;
                insert = op.insert;
            },
            0, chain_edit::hosted(a));
    CHECK(rig.ok && insert != 0);
    Player play(rig, true);
    CHECK(chain_edit::up(rig, play));
    CHECK(rig.roll());
    // The sine of 0.14 at the centre of the -3 dB pan law: 0.0990 on each side.
    CHECK(play.until([&](Player& p) { return heard::peak(p.left) > 0.098f; }, 2000) > 0);
    CHECK(rig.engine->state().track(0).latency_frames == mix_move::kQuantum);

    chain_edit::Steps step;
    chain_edit::Limit measured;
    CHECK(chain_edit::measure(play, step, measured));
    const float full = measured.level;

    // From the request until 200 blocks after the new latency is in.
    const auto change = [&](float value, uint32_t latency, float level) {
        const uint64_t seq = rig.submit(model::Operation{model::SetInsertParams{insert, {{"latched", value}}}});
        float worst = 0.0f, lowest = full, now = 0.0f;
        int after = 0;
        for (int n = 0; n < 8000 && after < 200; ++n) {
            if (!play.block()) return false;
            now = heard::peak(play.left);
            worst = std::max(worst, step(play.left));
            lowest = std::min(lowest, now);
            if (rig.engine->state().track(0).latency_frames == latency) ++after;
        }
        const auto* r = rig.find(seq);
        std::printf("  latched %g: %d blocks at latency %u, level %g, lowest %g, largest step %g (limit %g)\n", value,
                    after, latency, now, lowest, worst, measured.value());
        return r != nullptr && r->result == sonora::DispatchResult::Ok && after >= 200 && now > 0.8f * level &&
               now < 1.2f * level && lowest > 0.2f * full && worst <= measured.value();
    };
    CHECK(change(1.0f, mix_move::kQuantum + kLate, 0.5f * full));
    CHECK(change(0.0f, mix_move::kQuantum, full));
    CHECK(rig.session.transport().state() == sonora::TransportState::Rolling);
    CHECK((chain_edit::running(rig) & 1u) != 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const chain_edit::Args a = chain_edit::parse(argc, argv);
    if (a.host.empty()) {
        std::fprintf(stderr, "usage: --host HOST --bundle BUNDLE\n");
        return 2;
    }
    if (run(a) != 0) return 1;
    std::printf("plugin reconfigure heard: ok\n");
    return 0;
}
