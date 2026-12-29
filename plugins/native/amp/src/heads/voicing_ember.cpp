// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ember as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in ember.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Four stages into a small pair: thick, early to sag.
HeadSpec ember_voice(const HeadSwitches& s) {
    CascadeChannel c;
    add(c, cascade_stage(1.5e3, 70.0, 10e3, 0.12, 68e3));
    add(c, cascade_stage(1.8e3, 150.0, 7e3, 0.05));
    add(c, cascade_stage(8.2e3, 80.0, 6.5e3, 0.22, 470e3, false));
    add(c, cascade_stage(1.5e3, 40.0, 7e3, 0.6));
    c.stack = kBritishStack;
    c.stack_after = 3;
    c.gain_at_noon = 0.18;
    c.drive_at_noon = 0.28;
    c.body_hz = 150.0;
    c.body_db = 8.0;
    c.snub_hz = 4200.0;
    c.power = small_pentodes(0.20);
    c.output_ohms = 4.0;
    if (s.half_power) c.power.supply_v = 250.0;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    tone_bank(c.knobs, 0);
    return played(c, ember(s));
}

}  // namespace sonora::native::amp
