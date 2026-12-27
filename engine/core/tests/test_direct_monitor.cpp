// SPDX-License-Identifier: GPL-3.0-or-later
//
// Low latency monitoring (ADR-0394): a monitored input reaches the outputs in
// the callback it arrived in, whatever its inserts and buses cost; its fader,
// its buses' faders and mutes still hold; its sends stay late; a path to other
// outputs and a bounce are left as they were; the switch never jumps.
#include <cstdio>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "routing_rig.h"
#include "sonora/master_tap.h"

namespace {

using namespace routing_rig;
using playback_test::heap_untouched;
using playback_test::reset_heap_counts;

constexpr uint32_t kLatency = 100;

// now(t) + late(t - kLatency), on both sides of the pair at `first`.
bool plays(Rig& rig, float now, float late, uint32_t first = 0) {
    settle(rig);
    const int64_t at = rig.frame;
    rig.block();
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float want = signal(at + i) * now + signal(at + i - kLatency) * late;
        for (uint32_t side = 0; side < 2; ++side) {
            if (std::fabs(rig.out[first + side][i] - want) <= 1e-5f) continue;
            std::fprintf(stderr, "  frame %u side %u: %g want %g\n", i, side,
                         rig.out[first + side][i], want);
            return false;
        }
    }
    return true;
}

int through_an_insert_and_a_bus() {
    Rig rig(1);
    Session& s = *rig.session;
    DelayRunner runner(1, 4096);
    s.set_insert_chains(&runner);
    s.tracks()[0]->set_gain(0.5f);
    s.set_aux(0, 0.5f, 0.0f, false);
    s.set_aux(1, 1.0f, 0.0f, false);
    s.set_send(0, 0, 0.5f, 0.0f, true, false, false);
    DelayLinePool pool(s.delay_lines());
    CHECK(rig.publish(rig.plan({latent_chain(0, kLatency)}, {{0, 0, 1}}, 2, {0, 1}, pool, {0})));
    reset_heap_counts();
    CHECK(plays(rig, 0.0f, 0.25f + 0.25f));
    // The dry sound at once; the send as late as it was.
    s.direct_monitor().set_on(true);
    CHECK(plays(rig, 0.25f, 0.25f));
    // The bus it goes through and its own mute still hold.
    s.set_aux(0, 0.0f, 0.0f, false);
    CHECK(plays(rig, 0.0f, 0.25f));
    s.set_aux(0, 0.5f, 0.0f, true);
    CHECK(plays(rig, 0.0f, 0.25f));
    s.set_aux(0, 0.5f, 0.0f, false);
    s.tracks()[0]->set_muted(true);
    CHECK(plays(rig, 0.0f, 0.0f));
    s.tracks()[0]->set_muted(false);
    s.set_bus_gain(0.5f);
    CHECK(plays(rig, 0.125f, 0.125f));
    s.set_bus_gain(1.0f);
    // A track that is not hearing its input is the graph's: silent here.
    s.tracks()[0]->set_monitor(sonora::Track::Monitor::Off);
    CHECK(plays(rig, 0.0f, 0.0f));
    s.tracks()[0]->set_monitor(sonora::Track::Monitor::Input);
    CHECK(plays(rig, 0.25f, 0.25f));
    s.direct_monitor().set_on(false);
    CHECK(plays(rig, 0.0f, 0.5f));
    CHECK(heap_untouched());
    s.set_insert_chains(nullptr);
    return 0;
}

int the_switch_never_jumps() {
    Rig rig(1);
    Session& s = *rig.session;
    DelayRunner runner(1, 4096);
    s.set_insert_chains(&runner);
    DelayLinePool pool(s.delay_lines());
    CHECK(rig.publish(rig.plan({latent_chain(0, kLatency)}, {}, 0, {}, pool)));
    settle(rig);
    // Both paths carry 1 to 2 and their weights add to 1, so what is heard
    // stays there through the crossfade; a gap or a doubling would not.
    for (int turn = 0; turn < 6; ++turn) {
        s.direct_monitor().set_on(turn % 2 == 0);
        for (int b = 0; b < 3; ++b) {
            rig.block();
            for (uint32_t i = 0; i < kBlock; ++i) {
                CHECK(rig.out[0][i] >= 1.0f - 1e-5f && rig.out[0][i] <= 2.0f + 1e-5f);
            }
        }
    }
    s.set_insert_chains(nullptr);
    return 0;
}

int other_outputs_and_a_bounce_are_left_alone() {
    Rig rig(1);
    Session& s = *rig.session;
    DelayRunner runner(1, 4096);
    s.set_insert_chains(&runner);
    s.set_aux(0, 1.0f, 0.0f, false);
    s.direct_monitor().set_on(true);
    DelayLinePool pool(s.delay_lines());
    // Bus 0 is a path to outputs 3-4: the monitor pair must stay silent.
    CHECK(rig.publish(rig.plan({latent_chain(0, kLatency)}, {}, 1, {0}, pool, {0}, {kNoBus}, 0.0f,
                               {2})));
    CHECK(plays(rig, 0.0f, 0.0f, 0));
    CHECK(plays(rig, 0.0f, 1.0f, 2));
    // On the Master, while a bounce takes it: as with the switch off.
    CHECK(rig.publish(rig.plan({latent_chain(0, kLatency)}, {}, 1, {0}, pool, {kNoBus})));
    CHECK(plays(rig, 1.0f, 0.0f));
    sonora::MasterTap tap(4096);
    s.set_master_tap(&tap);
    CHECK(plays(rig, 0.0f, 1.0f));
    s.set_master_tap(nullptr);
    CHECK(plays(rig, 1.0f, 0.0f));
    s.set_insert_chains(nullptr);
    return 0;
}

}  // namespace

int main() {
    int failed = through_an_insert_and_a_bus();
    failed += the_switch_never_jumps();
    failed += other_outputs_and_a_bounce_are_left_alone();
    std::printf("direct_monitor: %s\n", failed == 0 ? "ok" : "FAILED");
    return failed == 0 ? 0 : 1;
}
