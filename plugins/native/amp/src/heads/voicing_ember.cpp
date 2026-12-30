// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ember as a cascade (ADR-0417 amendment 3).
// The shape and the parts are the printed circuit's (ember.cpp): its four
// cathodes with the third one cold and the others' 1 uF, the coupling
// capacitors the grids charge, the series networks ahead of the second valve
// and of the third, the stack after the fourth, a pair of small pentodes with
// no feedback loop. The figures of the Fitted table are not circuit claims
// (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

constexpr Fitted kFitted = {{41.586, 225.06, 168.91, 4.0776},
                            {4390.5, 30000.0, 6013.4, 2809.3},
                            {0.83609, 0.93848, 0.70092, 0.99357},
                            0.038892, 0.0956, 142.76, 0.17726, 120.31, 5.8482,
                            1588.5, 8.4897, 16668.0, 2930.4, 108.74, 90.0};

}  // namespace

// Four stages into a small pair: thick, early to sag.
HeadSpec ember_voice(const HeadSwitches& s) {
    CascadeChannel c;
    c.cathode_f[0] = c.cathode_f[1] = c.cathode_f[3] = 1e-6;
    c.coupling_f[1] = 2.2e-9;
    c.coupling_f[2] = c.coupling_f[3] = 22e-9;
    add(c, cascade_stage(1.5e3, 0.0, 0.0, 0.0, 68e3));
    add(c, cascade_stage(1.8e3, 0.0, 0.0, 0.0, 10e3));
    add(c, cascade_stage(10e3, 0.0, 0.0, 0.0, 470e3, false));
    add(c, cascade_stage(1.5e3, 0.0, 0.0, 0.0, 470e3));
    // The printed 470k // 470 pF into 470k, after the second valve.
    c.shelf_floor[1] = 0.5;
    c.shelf_hz[1] = 720.0;
    // The printed stack.
    c.stack = {250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};
    c.stack_after = 3;
    apply(c, kFitted);
    c.power = small_pentodes();
    if (s.half_power) c.power.supply_v = 250.0;
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    c.oversample = 2;
    c.up_share = 0.2;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    tone_bank(c.knobs, 0);
    const HeadSpec printed = ember(s);
    power_end(c, printed.power, long_tail_47k(280.0), 70.3, kSmallCoreHz);
    // No bias shift here (ADR-0417 amendment 6): with this model's blocking and
    // cathode shift the head, Gain nearly shut, is 6 dB further from its
    // circuit's treble at 6 to 12 kHz, and the circuit has both parts.
    c.parts.coupling_f = 0.0;
    c.parts.cathode_ohms = 0.0;
    return played(c, printed);
}

}  // namespace sonora::native::amp
