// SPDX-License-Identifier: GPL-3.0-or-later
//
// A soloed aux return is heard alone (ADR-0024 §4, amended 2026-12-27): what
// feeds it by a send loses its dry path and its other sends; what feeds it by
// its output still plays through it; a strip soloed for itself keeps its own.
#include <cstdio>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "routing_rig.h"

namespace {

using namespace routing_rig;
using playback_test::heap_untouched;
using playback_test::reset_heap_counts;

bool plays(Rig& rig, float factor) {
    settle(rig);
    const int64_t at = rig.frame;
    rig.block();
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float want = signal(at + i) * factor;
        if (std::fabs(rig.out[0][i] - want) > 1e-5f || std::fabs(rig.out[1][i] - want) > 1e-5f) {
            std::fprintf(stderr, "  frame %u: L %g R %g want %g\n", i, rig.out[0][i], rig.out[1][i],
                         want);
            return false;
        }
    }
    return true;
}

int a_return_without_its_dry_tracks() {
    Rig rig(3);
    Session& s = *rig.session;
    // Track 0 at -6 dB on the Master, sending to buses 0 and 1; track 1 on
    // the Master only; track 2 into bus 0 by its output.
    s.tracks()[0]->set_gain(0.5f);
    s.tracks()[1]->set_gain(0.25f);
    s.tracks()[2]->set_gain(0.125f);
    s.set_send(0, 0, 0.5f, 0.0f, true, false, false);    // post-fader
    s.set_send(0, 1, 0.25f, 0.0f, true, false, false);
    s.set_aux(0, 1.0f, 0.0f, false, false);
    s.set_aux(1, 1.0f, 0.0f, false, false);
    DelayLinePool pool(s.delay_lines());
    CHECK(rig.publish(rig.plan({}, {{0, 0, 0}, {0, 1, 1}}, 2, {0, 1}, pool, {kNoBus, kNoBus, 0})));
    reset_heap_counts();
    CHECK(plays(rig, 0.5f + 0.25f + 0.25f + 0.125f + 0.125f));
    // Bus 0 alone: its send and the track routed into it. Not track 0's dry
    // sound, and not what track 0 sends to bus 1.
    s.set_aux_solo(0, true);
    CHECK(plays(rig, 0.25f + 0.125f));
    // Track 0 soloed as well: all of it again.
    s.tracks()[0]->set_soloed(true);
    CHECK(plays(rig, 0.5f + 0.25f + 0.125f + 0.125f));
    s.tracks()[0]->set_soloed(false);
    // Solo safe is heard whatever is soloed.
    s.tracks()[0]->set_solo_safe(true);
    CHECK(plays(rig, 0.5f + 0.25f + 0.125f + 0.125f));
    s.tracks()[0]->set_solo_safe(false);
    s.set_aux_solo(0, false);
    CHECK(plays(rig, 0.5f + 0.25f + 0.25f + 0.125f + 0.125f));
    CHECK(heap_untouched());
    return 0;
}

int a_bus_that_sends_to_the_return() {
    Rig rig(2);
    Session& s = *rig.session;
    // Tracks 0 and 1 into bus 0 (drums), which sends to bus 1 (reverb).
    s.tracks()[0]->set_gain(0.5f);
    s.tracks()[1]->set_gain(0.25f);
    s.set_aux(0, 1.0f, 0.0f, false, false);
    s.set_aux(1, 1.0f, 0.0f, false, true);
    s.set_send(2 + 0, 0, 0.5f, 0.0f, true, false, false);   // strips: tracks, then buses
    DelayLinePool pool(s.delay_lines());
    CHECK(rig.publish(rig.plan({}, {{2, 0, 1}}, 2, {0, 1}, pool, {0, 0})));
    reset_heap_counts();
    CHECK(plays(rig, 0.75f * 0.5f));
    // A track soloed beside the reverb plays through its bus.
    s.tracks()[0]->set_soloed(true);
    CHECK(plays(rig, 0.75f + 0.75f * 0.5f));
    CHECK(heap_untouched());
    return 0;
}

}  // namespace

int main() {
    int failed = a_return_without_its_dry_tracks();
    failed += a_bus_that_sends_to_the_return();
    std::printf("solo_routes: %s\n", failed == 0 ? "ok" : "FAILED");
    return failed == 0 ? 0 : 1;
}
