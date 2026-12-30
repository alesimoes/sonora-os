// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apex as a cascade (ADR-0417 amendment 3).
// The shape and the parts are the printed circuit's (apex.cpp): each channel's
// valves with their cathode resistors and capacitors, the coupling capacitors
// the grids charge, the series network round the Gain pot after the first, the
// capacitor across the lead's pot, each channel's own stack after the last
// stage, and its 6L6 pairs. The lead's sixth valve, a unity-gain feedback
// stage, is left out. The figures of the Fitted tables are not circuit claims
// (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

void stage(CascadeChannel& c, double r_cathode, double cathode_f, double coupling_f, double r_source = 220e3,
           bool bypassed = true) {
    c.cathode_f[c.stages] = cathode_f;
    c.coupling_f[c.stages] = coupling_f;
    add(c, cascade_stage(r_cathode, 0.0, 0.0, 0.0, r_source, bypassed));
}

// The stack is after the last stage, the Gain pot after the first.
void printed_places(CascadeChannel& c, const dsp::ToneStackCircuit& stack) {
    c.stack = stack;
    c.stack_after = c.stages - 1;
    c.gain_after = 0;
}

constexpr Fitted kClean = {{18.316, 70.163},
                           {9369.3, 12607.0},
                           {0.24109, 0.25768},
                           0.050011, 0.29134, 962.11, 0.43618, 53.856, 7.4096,
                           3629.5, -4.3617, 13829.0, 2756.7, 75.169, 71.633};
constexpr Fitted kCrunch = {{37.784, 40.349, 111.93, 8.3329},
                            {3203.4, 22885.0, 46679.0, 3205.6},
                            {0.48547, 0.89437, 0.021718, 0.35002},
                            0.21032, 2.0547, 597.9, 0.26563, 296.75, -9.9632,
                            2887.4, -12.0, 5918.1, 5311.1, 106.68, 90.0};
constexpr Fitted kLead = {{7.1198, 84.215, 23.442, 2.4517, 17.476},
                          {10141.0, 6471.9, 1636.9, 19285.0, 3922.2},
                          {0.20149, 0.055524, 0.072739, 0.043891, 0.24142},
                          3.4445, 0.044047, 763.79, 0.15414, 99.252, 10.0,
                          3214.8, -4.4793, 12297.0, 1538.0, 98.197, 8.3592};

// V1A, the Gain pot, V6B.
CascadeChannel clean_channel() {
    CascadeChannel c;
    stage(c, 1.5e3, 1e-6, 0.0, 68e3);
    stage(c, 1.5e3, 22e-6, 4.7e-9);
    printed_places(c, {250e3, 250e3, 25e3, 100e3, 250e-12, 100e-9, 22e-9});
    apply(c, kClean);
    c.presence_step_db = 0.99;
    c.depth_step_db = 0.66;
    return c;
}

// V1A, the Gain pot, V5B, V5A (unbypassed), V6B.
CascadeChannel crunch_channel() {
    CascadeChannel c;
    stage(c, 1.5e3, 1e-6, 0.0, 68e3);
    stage(c, 1.5e3, 22e-6, 4.7e-9);
    stage(c, 1.5e3, 0.0, 4.7e-9, 220e3, false);
    stage(c, 1.5e3, 22e-6, 3.3e-9);
    printed_places(c, {250e3, 250e3, 25e3, 47e3, 470e-12, 100e-9, 22e-9});
    apply(c, kCrunch);
    c.presence_step_db = 0.585;
    c.depth_step_db = 0.137;
    return c;
}

// V1B, the Gain pot, V2B, V2A (cold), V3B, V3A.
CascadeChannel lead_channel() {
    CascadeChannel c;
    stage(c, 1.8e3, 1e-6, 0.0, 68e3);
    stage(c, 1.8e3, 1e-6, 22e-9);
    stage(c, 5.1e3, 0.0, 1e-9, 470e3, false);
    stage(c, 1.8e3, 1e-6, 22e-9);
    stage(c, 2.2e3, 0.0, 22e-9, 220e3, false);
    printed_places(c, {250e3, 1e6, 25e3, 47e3, 470e-12, 22e-9, 22e-9});
    // Only the lead's printed Gain pot has the capacitor across it.
    c.gain_cap_f = 1.7734e-9;
    apply(c, kLead);
    c.presence_step_db = 0.85;
    c.depth_step_db = 0.805;
    return c;
}

}  // namespace

// Clean, crunch and lead, one bank each.
HeadSpec apex_voice(const HeadSwitches& s) {
    const std::uint32_t channel = std::min<std::uint32_t>(s.channel, 2);
    CascadeChannel c = channel == 0 ? clean_channel() : channel == 1 ? crunch_channel() : lead_channel();
    c.power = beam_tetrodes();
    c.knobs.gain = knob(channel_knob(HeadKnob::Gain, channel));
    c.knobs.master = knob(channel_knob(HeadKnob::Master, channel));
    c.knobs.presence = knob(channel_knob(HeadKnob::Presence, channel));
    tone_bank(c.knobs, channel);
    c.knobs.depth = knob(HeadKnob::Depth);
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    if (channel == 1) c.oversample = 4;  // the crunch clips hardest: 16x
    if (channel != 0) c.up_share = channel == 1 ? 0.28 : 0.38;
    const HeadSpec printed = apex(s);
    power_end(c, printed.power, inverter_pair(400.0), 4.55, kLargeCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
