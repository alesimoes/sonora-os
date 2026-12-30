// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apex as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (apex.cpp): each channel's valves with
// their cathodes, the series network round the Gain pot after the first, the
// capacitor across the lead's pot, each channel's own stack after the last
// stage, and its 6L6 pairs. The other figures are fitted so that level and band
// balance stay near that circuit's renders through the same cabinet; none is a
// circuit claim.
//
// Fitted rather than printed: the couplings and roll-offs (one pole each stands
// for a whole network), the two bells (they stand for the follower's shelf,
// which the cascade has not), and the lead's sixth valve, a unity-gain
// feedback stage, is left out.
//
// An earlier voicing was a generic clean, crunch and high-gain set: a bell of
// 5 dB at 130 Hz on the crunch, no series network, other stacks, other power
// tubes. At noon the crunch was 1 LU loud and 3 dB heavy below 1 kHz against
// the circuit, and 6 dB dark above 6 kHz; turned down it was up to 13 LU quiet.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

void stage(CascadeChannel& c, double r_cathode, double coupling_hz, double plate_hz, double divider,
           double r_source = 220e3, bool bypassed = true) {
    add(c, cascade_stage(r_cathode, coupling_hz, plate_hz, divider, r_source, bypassed));
}

// The stack is after the last stage, the Gain pot after the first.
void printed_places(CascadeChannel& c, const dsp::ToneStackCircuit& stack) {
    c.stack = stack;
    c.stack_after = c.stages - 1;
    c.gain_after = 0;
}

// V1A, the Gain pot, V6B.
CascadeChannel clean_channel() {
    CascadeChannel c;
    stage(c, 1.5e3, 5.4, 36e3, 0.0846, 68e3);
    stage(c, 1.5e3, 68.0, 11e3, 0.328);
    printed_places(c, {250e3, 250e3, 25e3, 100e3, 250e-12, 100e-9, 22e-9});
    c.lift_hz = 3000.0;
    c.lift_floor = 0.377;
    c.gain_at_noon = 0.014;
    c.drive_at_noon = 0.373;
    c.body_hz = 54.0;
    c.body_db = 3.9;
    c.scoop_hz = 1310.0;
    c.scoop_db = 3.64;
    c.snub_hz = 14.5e3;
    c.presence_hz = 2760.0;
    c.presence_step_db = 0.99;
    c.depth_hz = 74.0;
    c.depth_step_db = 0.66;
    c.output_ohms = 4.34;
    return c;
}

// V1A, the Gain pot, V5B, V5A (unbypassed), V6B.
CascadeChannel crunch_channel() {
    CascadeChannel c;
    stage(c, 1.5e3, 35.0, 15.4e3, 0.721, 68e3);
    stage(c, 1.5e3, 77.0, 8.1e3, 0.626);
    stage(c, 1.5e3, 196.0, 2.27e3, 0.0204, 220e3, false);
    stage(c, 1.5e3, 43.0, 2.13e3, 0.075);
    printed_places(c, {250e3, 250e3, 25e3, 47e3, 470e-12, 100e-9, 22e-9});
    c.lift_hz = 360.0;
    c.lift_floor = 0.16;
    c.gain_at_noon = 0.29;
    c.drive_at_noon = 0.733;
    c.body_hz = 418.0;
    c.body_db = -7.5;
    c.scoop_hz = 2590.0;
    c.scoop_db = -7.1;
    c.snub_hz = 5800.0;
    c.presence_hz = 4630.0;
    c.presence_step_db = 0.585;
    c.depth_hz = 108.0;
    c.depth_step_db = 0.137;
    c.output_ohms = 21.3;
    return c;
}

// V1B, the Gain pot, V2B, V2A (cold), V3B, V3A.
CascadeChannel lead_channel() {
    CascadeChannel c;
    stage(c, 1.8e3, 3.1, 23e3, 0.0839, 68e3);
    stage(c, 1.8e3, 51.0, 7.5e3, 0.0514);
    stage(c, 5.1e3, 59.0, 2.76e3, 0.0953, 470e3, false);
    stage(c, 1.8e3, 28.0, 4.8e3, 0.0329);
    stage(c, 2.2e3, 8.7, 4.2e3, 0.364, 220e3, false);
    printed_places(c, {250e3, 1e6, 25e3, 47e3, 470e-12, 22e-9, 22e-9});
    // Only the lead's printed Gain pot has the capacitor across it.
    c.gain_cap_f = 1e-9;
    c.lift_hz = 585.0;
    c.lift_floor = 0.334;
    c.gain_at_noon = 2.92;
    c.drive_at_noon = 0.047;
    c.body_hz = 161.0;
    c.body_db = 6.2;
    c.scoop_hz = 504.0;
    c.scoop_db = 0.23;
    c.snub_hz = 16e3;
    c.presence_hz = 1725.0;
    c.presence_step_db = 0.85;
    c.depth_hz = 73.0;
    c.depth_step_db = 0.805;
    c.output_ohms = 5.2;
    return c;
}

}  // namespace

// Clean, crunch and lead, one bank each.
HeadSpec apex_voice(const HeadSwitches& s) {
    const std::uint32_t channel = std::min<std::uint32_t>(s.channel, 2);
    CascadeChannel c = channel == 0 ? clean_channel() : channel == 1 ? crunch_channel() : lead_channel();
    c.power = beam_tetrodes(channel == 0 ? 0.122 : channel == 1 ? 0.064 : 0.149);
    c.knobs.gain = knob(channel_knob(HeadKnob::Gain, channel));
    c.knobs.master = knob(channel_knob(HeadKnob::Master, channel));
    c.knobs.presence = knob(channel_knob(HeadKnob::Presence, channel));
    tone_bank(c.knobs, channel);
    c.knobs.depth = knob(HeadKnob::Depth);
    return played(c, apex(s));
}

}  // namespace sonora::native::amp
