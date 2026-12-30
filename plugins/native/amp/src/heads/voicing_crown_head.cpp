// SPDX-License-Identifier: GPL-3.0-or-later
//
// Crown head as a cascade (ADR-0417 amendment 3).
// The shape and the parts are the printed circuit's (crown_head.cpp): the
// first cathode's 0.68 uF, the two unbypassed ones, the coupling capacitors
// the grids charge and the two printed 470k // 470 pF networks. The figures of
// the Fitted table are not circuit claims (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

constexpr Fitted kFitted = {{7.9918, 67.27, 64.412},
                            {60000.0, 60000.0, 1358.5},
                            {1.6, 0.49368, 0.25606},
                            0.46455, 2.7366, 3348.5, 0.42324, 106.68, -5.134,
                            250.0, -5.774, 8138.0, 2849.6, 106.99, 8.4252};

}  // namespace

// Preamp gain and master: a cold second stage, mid-forward.
HeadSpec crown_head_voice(const HeadSwitches& s) {
    CascadeChannel c;
    c.cathode_f[0] = 0.68e-6;
    c.coupling_f[1] = c.coupling_f[2] = 22e-9;
    add(c, cascade_stage(2.7e3, 0.0, 0.0, 0.0, 68e3));
    add(c, cascade_stage(10e3, 0.0, 0.0, 0.0, 470e3, false));
    // 820 ohm with no capacitor, as printed.
    add(c, cascade_stage(820.0, 0.0, 0.0, 0.0, 220e3, false));
    // 470k // 470 pF into the 1M pot, then into 470k.
    c.shelf_floor[0] = 1.0 / 1.47;
    c.shelf_floor[1] = 0.5;
    c.shelf_hz[0] = c.shelf_hz[1] = 720.0;
    // The printed Gain pot's capacitor, smaller here: the shelves carry the
    // treble that the fit once asked of it alone.
    c.gain_cap_f = 3.3191e-10;
    c.stack = kBritishStack;
    c.stack_after = 2;
    apply(c, kFitted);
    c.power = big_pentodes();
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    c.oversample = 2;
    c.up_share = 0.2;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    const HeadSpec printed = crown_head(s);
    power_end(c, printed.power, inverter_pair(350.0), 8.85, kLargeCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
