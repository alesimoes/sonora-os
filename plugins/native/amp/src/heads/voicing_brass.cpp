// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in brass.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// No master: its Gain drives the power valves. Cascade off is two channels side
// by side, the first bright ("jumpered"); on, one into the other.
HeadSpec brass_voice(const HeadSwitches& s) {
    CascadeChannel c;
    if (s.cascade) {
        add(c, cascade_stage(2.7e3, 80.0, 10e3, 0.12, 68e3));
        add(c, cascade_stage(1.5e3, 120.0, 9e3, 0.12, 470e3));
        add(c, cascade_stage(10e3, 60.0, 8e3, 0.7, 470e3, false));
        c.gain_after = 0;
        c.gain2_after = 1;
        c.stack_after = 2;
        c.gain_at_noon = 0.3;
    } else {
        add(c, cascade_stage(1.5e3, 60.0, 11e3, 0.35, 68e3));
        add(c, cascade_stage(1.5e3, 60.0, 10e3, 0.6, 470e3));
        c.jumpered = true;
        c.stack_after = 1;
        c.gain_at_noon = 0.16;
    }
    c.stack = kBritishStack;
    c.power = big_pentodes(0.14);
    c.drive_at_noon = 0.9;
    c.body_hz = 150.0;
    c.body_db = 5.0;
    c.snub_hz = 6000.0;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.gain2 = knob(HeadKnob::Gain2);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    return played(c, brass(s));
}

}  // namespace sonora::native::amp
