// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crown head as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (crown_head.cpp). The figures are fitted
// so that level and band balance stay near that circuit's renders through the
// same cabinet; none is a circuit claim.
//
// An earlier voicing had none of the printed series networks (470k // 470p
// ahead of the Gain pot and of the two grids after it) and boosted 160 Hz: it
// was 4 dB heavy from 120 to 300 Hz and 5 to 11 dB dark above 1 kHz.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Preamp gain and master: a cold second stage, mid-forward.
HeadSpec crown_head_voice(const HeadSwitches& s) {
    CascadeChannel c;
    // The roll-offs and the snub below are what keeps the aliasing under
    // -70 dBc with the printed treble lift ahead of the clipping stages.
    add(c, cascade_stage(2.7e3, 26.0, 18.5e3, 0.217, 68e3));
    add(c, cascade_stage(10e3, 30.0, 15.5e3, 0.13, 470e3, false));
    // 820 ohm with no capacitor, as printed.
    add(c, cascade_stage(820.0, 20.0, 6.4e3, 1.0, 220e3, false));
    // One shelf for the three printed 470k // 470p networks (alone they would
    // be a floor of 0.68, 0.5 and 0.5 from 720 Hz).
    c.lift_hz = 500.0;
    c.lift_floor = 0.26;
    // The printed Gain pot's capacitor: without it a low Gain went dark and
    // near silent.
    c.gain_cap_f = 1e-9;
    c.stack = kBritishStack;
    c.stack_after = 2;
    c.gain_at_noon = 1.54;
    c.drive_at_noon = 1.14;
    c.snub_hz = 4900.0;
    c.power = big_pentodes(0.12);
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    return played(c, crown_head(s));
}

}  // namespace sonora::native::amp
