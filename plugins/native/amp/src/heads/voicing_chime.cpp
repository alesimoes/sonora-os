// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chime as a cascade (ADR-0417 amendment 3).
// The shape and the parts named below are the printed circuit's (chime.cpp);
// the levels and roll-offs are fitted so that level and band balance stay near
// that circuit's renders through the same cabinet. None of the fitted figures
// is a circuit claim.
//
// An earlier voicing coupled the Gain pot at 60 Hz. The print has 500 pF into
// a 500k pot, a corner near 580 Hz, and without it the head was thick at
// 120-300 Hz and hollow and dark above. It also drove the valves far less than
// the circuit, which is well into its grids by noon.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

// 500 pF into the 500k track and the first plate's some 55k behind it.
constexpr double kVolumeCouplingHz = 576.0;
constexpr double kPreampSupplyV = 275.0;

}  // namespace

// Small pentodes, no loop: chimes clean at low Gain and breaks up early.
HeadSpec chime_voice(const HeadSwitches& s) {
    CascadeChannel c;
    StageSpec input = cascade_stage(1.5e3, 30.0, 5000.0, 0.153, 68e3);
    input.r_plate = 220e3;
    input.supply_v = kPreampSupplyV;
    // Unbypassed, as printed: the gain stage ahead of the direct follower.
    StageSpec gain = cascade_stage(1.5e3, kVolumeCouplingHz, 4000.0, 0.6, 220e3, false);
    gain.supply_v = kPreampSupplyV;
    add(c, input);
    add(c, gain);
    c.stack = kChimeStack;
    c.stack.c_treble = 50e-12;
    c.stack_after = 1;
    c.gain_at_noon = 0.95;
    // More reaches the aliasing and hum bars through the power stage.
    c.drive_at_noon = 1.07;
    c.body_db = -2.0;
    // The print has no plate snubbers: this is out of the way.
    c.snub_hz = 30000.0;
    c.power = small_pentodes(0.22);
    // No loop round the pentodes: the speaker's impedance shapes the response.
    c.output_ohms = 6.3;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    c.knobs.bass = knob(HeadKnob::Bass);
    c.knobs.treble = knob(HeadKnob::Treble);
    c.knobs.cut = knob(HeadKnob::Cut);
    c.knobs.bright = knob(HeadKnob::Bright);
    // The print's 100 pF is barely heard once the valves clip: fitted to what
    // the switch adds on the circuit (sound_chime.cpp).
    c.bright_max = 0.5;
    return played(c, chime(s));
}

}  // namespace sonora::native::amp
