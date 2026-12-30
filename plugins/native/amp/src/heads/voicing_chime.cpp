// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chime as a cascade (ADR-0417 amendment 3).
// The shape and the parts named below are the printed circuit's (chime.cpp):
// the 25 uF and the unbypassed cathode, the 500 pF the second grid charges,
// the logarithmic Treble and the fixed 10k where a Middle would be. The
// figures of the Fitted table are not circuit claims (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

constexpr double kPreampSupplyV = 275.0;

constexpr Fitted kFitted = {{46.803, 89.02},
                            {60000.0, 60000.0},
                            {0.36895, 0.24054},
                            2.4876, 0.4821, 2155.3, 0.10268, 104.21, -12.0,
                            283.49, -7.0503, 30000.0, 3056.6, 105.33, 3.219};

}  // namespace

// Small pentodes, no loop: chimes clean at low Gain and breaks up early.
HeadSpec chime_voice(const HeadSwitches& s) {
    CascadeChannel c;
    StageSpec input = cascade_stage(1.5e3, 0.0, 0.0, 0.0, 68e3);
    input.r_plate = 220e3;
    input.supply_v = kPreampSupplyV;
    // Unbypassed, as printed: the gain stage ahead of the direct follower.
    StageSpec gain = cascade_stage(1.5e3, 0.0, 0.0, 0.0, 220e3, false);
    gain.supply_v = kPreampSupplyV;
    c.cathode_f[0] = 25e-6;
    c.coupling_f[1] = 500e-12;
    add(c, input);
    add(c, gain);
    c.stack = kChimeStack;
    c.stack.c_treble = 50e-12;
    c.stack_after = 1;
    // The print's fixed 10k is the whole of the stack's middle resistance.
    c.middle_fixed = 1.0;
    c.treble_log = true;
    apply(c, kFitted);
    c.power = small_pentodes();
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    c.knobs.bass = knob(HeadKnob::Bass);
    c.knobs.treble = knob(HeadKnob::Treble);
    c.knobs.cut = knob(HeadKnob::Cut);
    c.knobs.bright = knob(HeadKnob::Bright);
    // The print's 100 pF is barely heard once the valves clip: fitted to what
    // the switch adds on the circuit (sound_chime.cpp).
    c.bright_max = 0.10716;
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    c.oversample = 2;
    c.up_share = 0.38;
    const HeadSpec printed = chime(s);
    power_end(c, printed.power, long_tail_47k(275.0), 15.2, kSmallCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
