// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forge as a cascade (ADR-0417 amendment 3).
// The shape and the parts are the printed circuit's (forge.cpp): its valves
// with their cathode resistors and capacitors, the coupling capacitors the
// grids charge, the Master ahead of the recovery stage, its stack and the
// 500 pF the rhythm channel's Bright switch puts across its Gain pot. The
// figures of the Fitted tables are not circuit claims (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

// Treble, bass, middle, slope, then 270 pF, 100 nF, 47 nF. The notch switch
// leaves 68k more in series with the slope resistor.
dsp::ToneStackCircuit printed_stack(double mid_ohms, bool notch) {
    return {250e3, 250e3, mid_ohms, notch ? 101e3 : 33e3, 270e-12, 100e-9, 47e-9};
}

void stage(CascadeChannel& c, double r_cathode, double cathode_f, double coupling_f, double r_source = 220e3,
           double r_plate = 100e3) {
    StageSpec s = cascade_stage(r_cathode, 0.0, 0.0, 0.0, r_source);
    s.r_plate = r_plate;
    c.cathode_f[c.stages] = cathode_f;
    c.coupling_f[c.stages] = coupling_f;
    add(c, s);
}

// V1's halves in parallel: one valve on half the cathode resistor.
void input_stage(CascadeChannel& c) { stage(c, 685.0, 47e-6, 0.0, 68e3, 47e3); }

constexpr Fitted kLead = {{2.0, 259.47, 3.5282, 39.839},
                          {30840.0, 25494.0, 9234.3, 2277.3},
                          {0.99928, 0.28609, 0.1754, 0.74304},
                          0.054, 0.645, 278.4, 0.826, 40.984, -0.21644,
                          250.0, -12.0, 25088.0, 6704.3, 70.145, 12.949};
constexpr Fitted kBoosted = {{2.0, 259.47, 58.733, 3.5282, 39.839},
                             {30840.0, 25494.0, 48593.0, 9234.3, 2277.3},
                             {0.99928, 0.28609, 0.012664, 0.1754, 0.74304},
                             0.055076, 0.65593, 278.4, 0.826, 40.984, -0.21644,
                             250.0, -12.0, 25088.0, 6704.3, 70.145, 12.949};
constexpr Fitted kRhythm = {{31.819, 31.544, 60.368},
                            {34163.0, 60000.0, 32324.0},
                            {1.4271, 0.0074819, 1.6},
                            5.3408, 0.51837, 5000.0, 0.10447, 52.582, 2.0831,
                            415.52, -3.7449, 15300.0, 3041.9, 95.828, 0.96895};

// V1, V2, [the boost half of V3], V3 and its follower, V4B. The second stage's
// coupling is the 1 nF into the 1M pot.
CascadeChannel lead(bool boost) {
    CascadeChannel c;
    input_stage(c);
    stage(c, 1.5e3, 22e-6, 1e-9);
    if (boost) stage(c, 1.5e3, 22e-6, 47e-9);
    stage(c, 1.5e3, 22e-6, boost ? 22e-9 : 47e-9);
    stage(c, 1.5e3, 22e-6, 0.0, 220e3);
    c.stage[c.stages - 1].r_source = 20e3;
    c.stack = printed_stack(50e3, false);
    c.stack_after = c.stages - 2;
    c.gain2_after = c.stages - 2;  // the Master, ahead of V4B
    apply(c, boost ? kBoosted : kLead);
    c.presence_step_db = 0.36;
    c.depth_step_db = 0.44;
    return c;
}

// V1, the stack, the Gain pot, V2, the Master, V4B.
CascadeChannel rhythm(bool notch) {
    CascadeChannel c;
    input_stage(c);
    stage(c, 1.5e3, 1e-6, 0.0);
    stage(c, 1.5e3, 22e-6, 4.7e-9, 20e3);
    c.stack = printed_stack(25e3, notch);
    c.stack_after = 0;
    c.gain2_after = 1;  // the Master, ahead of V4B
    c.bright_cap_f = 500e-12;
    apply(c, kRhythm);
    c.presence_step_db = 0.34;
    c.depth_step_db = 0.49;
    return c;
}

}  // namespace

// Channel 0 the lead (the plain knobs), channel 1 clean to rhythm with the
// stack straight after the first stage.
HeadSpec forge_voice(const HeadSwitches& s) {
    const bool first = s.channel == 0;
    CascadeChannel c = first ? lead(s.boost) : rhythm(s.notch);
    c.power = beam_tetrodes();
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    c.oversample = first && !s.boost ? 2 : 4;
    c.up_share = first && !s.boost ? 0.18 : 0.2;
    c.knobs.gain = knob(first ? HeadKnob::Gain : HeadKnob::Gain2);
    // As the second pot, so that it sits where it is printed: before V4B.
    c.knobs.gain2 = knob(first ? HeadKnob::Master : HeadKnob::Master2);
    if (!first) c.knobs.bright = knob(HeadKnob::Bright);
    tone_bank(c.knobs, first ? 0 : 1);
    c.knobs.presence = knob(HeadKnob::Presence);
    c.knobs.depth = knob(HeadKnob::Depth);
    const HeadSpec printed = forge(s);
    InverterSpec pi = inverter_pair(380.0);
    pi.r_bias = 680.0;
    pi.r_tail = 13.6e3;
    power_end(c, printed.power, pi, 4.84, kLargeCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
