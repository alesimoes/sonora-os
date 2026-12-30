// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forge as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (forge.cpp): its valves and their parts,
// the 1 nF in series with the lead's Gain pot, the Master ahead of the recovery
// stage, its stack, and on the rhythm channel the partly bypassed cathode. The
// other figures are fitted so that level and band balance stay near that
// circuit's renders through the same cabinet; none is a circuit claim.
//
// An earlier voicing was a generic high-gain and clean pair: a cold clipper
// and a bass bell the circuit has not, no series capacitor, other stacks and a
// fraction of its gain. It was up to 39 LU quieter than the circuit at a low
// Gain, 6 to 12 dB heavier below 300 Hz and up to 17 dB darker above 6 kHz.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

// Treble, bass, middle, slope, then 270 pF, 100 nF, 47 nF. The notch switch
// leaves 68k more in series with the slope resistor.
dsp::ToneStackCircuit printed_stack(double mid_ohms, bool notch) {
    return {250e3, 250e3, mid_ohms, notch ? 101e3 : 33e3, 270e-12, 100e-9, 47e-9};
}

void stage(CascadeChannel& c, double r_cathode, double coupling_hz, double plate_hz, double divider,
           double r_source = 220e3, double r_plate = 100e3) {
    StageSpec s = cascade_stage(r_cathode, coupling_hz, plate_hz, divider, r_source);
    s.r_plate = r_plate;
    add(c, s);
}

// V1's halves in parallel: one valve on half the cathode resistor.
void input_stage(CascadeChannel& c, double coupling_hz, double plate_hz, double divider) {
    stage(c, 685.0, coupling_hz, plate_hz, divider, 68e3, 47e3);
}

// V1, V2, [the boost half of V3], V3 and its follower, V4B. The second stage's
// coupling is the 1 nF into the 1M pot.
CascadeChannel lead(bool boost) {
    CascadeChannel c;
    input_stage(c, 5.9, 28e3, 1.0);
    stage(c, 1.5e3, 204.0, 28e3, boost ? 0.093 : 0.83);
    if (boost) stage(c, 1.5e3, 265.0, 27e3, 0.029);
    stage(c, 1.5e3, 5.0, 3200.0, 0.067);  // the 1 nF to ground on its plate
    stage(c, 1.5e3, 11.6, 5300.0, 1.0, 20e3);
    c.stack = printed_stack(50e3, false);
    c.stack_after = c.stages - 2;
    c.gain_at_noon = 0.0955;
    c.drive_at_noon = 0.583;
    c.gain2_after = c.stages - 2;  // the Master, ahead of V4B
    c.body_hz = 62.0;
    c.body_db = -1.3;
    c.snub_hz = 8800.0;
    c.scoop_hz = 328.0;
    c.scoop_db = -10.0;
    c.presence_hz = 6900.0;
    c.presence_step_db = 0.36;
    c.depth_hz = 60.0;
    c.depth_step_db = 0.44;
    return c;
}

// V1, the stack, the Gain pot, V2, the Master, V4B.
CascadeChannel rhythm(bool notch) {
    CascadeChannel c;
    input_stage(c, 22.0, 30e3, 0.74);
    stage(c, 1.5e3, 52.0, 30e3, 0.069);
    stage(c, 1.5e3, 40.0, 30e3, 1.0, 20e3);
    c.stack = printed_stack(25e3, notch);
    c.stack_after = 0;
    c.gain_at_noon = 0.47;
    c.drive_at_noon = 1.1;
    c.gain2_after = 1;  // the Master, ahead of V4B
    // The 1 uF on V2's cathode: full gain only well up the band.
    c.lift_hz = 1120.0;
    c.lift_floor = 0.16;
    c.body_hz = 72.0;
    c.body_db = 2.7;
    c.snub_hz = 4300.0;
    c.scoop_hz = 1150.0;
    c.scoop_db = 5.7;
    c.presence_hz = 4600.0;
    c.presence_step_db = 0.34;
    c.depth_hz = 65.0;
    c.depth_step_db = 0.49;
    return c;
}

}  // namespace

// Channel 0 the lead (the plain knobs), channel 1 clean to rhythm with the
// stack straight after the first stage.
HeadSpec forge_voice(const HeadSwitches& s) {
    const bool first = s.channel == 0;
    CascadeChannel c = first ? lead(s.boost) : rhythm(s.notch);
    c.power = beam_tetrodes(0.08);
    // Its clipping is the hardest of the heads': -70 dBc of aliasing with the
    // Gain at 10 needs 16x, which Standard plays (sound_forge.cpp; about 4x
    // the CPU). The sharper decimator is in both qualities.
    c.oversample = 4;
    c.up_share = 0.38;
    c.knobs.gain = knob(first ? HeadKnob::Gain : HeadKnob::Gain2);
    // As the second pot, so that it sits where it is printed: before V4B.
    c.knobs.gain2 = knob(first ? HeadKnob::Master : HeadKnob::Master2);
    if (!first) c.knobs.bright = knob(HeadKnob::Bright);
    tone_bank(c.knobs, first ? 0 : 1);
    c.knobs.presence = knob(HeadKnob::Presence);
    c.knobs.depth = knob(HeadKnob::Depth);
    return played(c, forge(s));
}

}  // namespace sonora::native::amp
