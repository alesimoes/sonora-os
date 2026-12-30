// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ember as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (ember.cpp): its four cathodes with the
// third one cold, no network round the Gain pot after the first, the
// series network with the capacitor across it, the stack after the fourth, a
// pair of small pentodes with no feedback loop. The other figures are fitted so
// that level and band balance stay near that circuit's renders through the same
// cabinet; none is a circuit claim.
//
// The fit is not the printed values taken one for one: with the printed gain the
// cascade stops following the playing (the circuit itself gives back 0.2 dB of
// 24) and aliases over the bar, and it has no grid blocking, so the corner ahead
// of the second valve stands in for the bass that blocking takes from the
// circuit. An earlier voicing invented a bell of 8 dB at 150 Hz, gave up most of
// the gain (5 LU short at noon, 30 with the Gain nearly shut) and left the
// series network out.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Four stages into a small pair: thick, early to sag.
HeadSpec ember_voice(const HeadSwitches& s) {
    CascadeChannel c;
    add(c, cascade_stage(1.5e3, 3.0, 21e3, 0.62, 68e3));
    add(c, cascade_stage(1.8e3, 810.0, 22e3, 0.75));
    add(c, cascade_stage(10e3, 12.0, 18e3, 0.56, 470e3, false));
    add(c, cascade_stage(1.5e3, 9.0, 3.2e3, 0.98));
    // The printed 470k with 470 pF across it, ahead of the cold stage.
    c.lift_hz = 260.0;
    c.lift_floor = 0.18;
    // The printed stack.
    c.stack = {250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};
    c.stack_after = 3;
    c.gain_at_noon = 0.048;
    c.drive_at_noon = 0.228;
    c.body_hz = 90.0;
    c.body_db = -0.35;
    c.scoop_hz = 1270.0;
    c.scoop_db = 8.0;
    c.snub_hz = 2900.0;
    c.power = small_pentodes(0.156);
    // Loop open: the speaker shapes it.
    c.output_ohms = 30.0;
    if (s.half_power) c.power.supply_v = 250.0;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    tone_bank(c.knobs, 0);
    return played(c, ember(s));
}

}  // namespace sonora::native::amp
