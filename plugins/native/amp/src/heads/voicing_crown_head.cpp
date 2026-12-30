// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crown head as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in crown_head.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Preamp gain and master: a cold second stage, mid-forward.
HeadSpec crown_head_voice(const HeadSwitches& s) {
    CascadeChannel c;
    add(c, cascade_stage(2.7e3, 80.0, 10e3, 0.14, 68e3));
    // Its coupling corner is where the recording's hum stays under the playing
    // with the capacitor below letting more through.
    add(c, cascade_stage(10e3, 130.0, 9e3, 0.12, 470e3, false));
    add(c, cascade_stage(1.5e3, 60.0, 8e3, 0.7));
    // The printed Gain pot's capacitor: without it a low Gain went dark and
    // near silent.
    c.gain_cap_f = 1e-9;
    c.stack = kBritishStack;
    c.stack_after = 2;
    c.gain_at_noon = 1.0;
    c.drive_at_noon = 0.8;
    c.body_hz = 160.0;
    c.body_db = 6.0;
    c.snub_hz = 5000.0;
    c.power = big_pentodes(0.12);
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    return played(c, crown_head(s));
}

}  // namespace sonora::native::amp
