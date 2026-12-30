// SPDX-License-Identifier: GPL-3.0-or-later
//
// Razor as a cascade (ADR-0417 amendment 3).
// The shape and the parts are the printed circuit's (razor.cpp): five of its
// stages with their cathode and plate resistors and capacitors (the 39k cold
// one unbypassed), the coupling capacitors the grids charge, a series network
// ahead of the Gain pot, the capacitor across the pot, the 1 nF the Bright
// switch adds on the first channel, and its stack after the last stage. The
// figures of the Fitted tables, the series network's and the pot capacitor
// among them, are not circuit claims (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

constexpr std::uint32_t kStages = 5;

constexpr Fitted kLead = {{2.0, 3.6855, 16.021, 23.752, 23.348},
                          {2973.2, 3403.9, 2710.5, 1562.7, 8546.8},
                          {0.013333, 0.30317, 0.34402, 0.027028, 0.025533},
                          1.3027, 0.32489, 189.34, 0.34406, 83.436, 7.0385,
                          8957.4, 11.795, 29480.0, 3742.2, 124.21, 5.3258};
constexpr Fitted kCrunch = {{2.0, 2.0, 5.098, 21.343, 2.0},
                            {2284.8, 1131.5, 4086.2, 1129.6, 11473.0},
                            {0.071753, 0.45525, 0.51395, 0.024208, 0.0088256},
                            0.20362, 0.23331, 501.31, 0.30144, 100.26, 10.0,
                            7743.1, 11.726, 30000.0, 3500.0, 110.0, 1.6185};
constexpr Fitted kClean = {{14.828, 12.505, 2.1192, 54.122, 5.0514},
                           {1725.2, 1506.0, 3547.5, 958.83, 1975.8},
                           {0.033004, 0.33852, 0.54646, 0.12072, 0.0039119},
                           0.1096, 0.43567, 381.95, 0.33181, 132.94, 8.5909,
                           9000.0, 7.7819, 18856.0, 3500.1, 109.92, 3.5802};

// V1, the Gain pot, V2, the cold clipper, V4 and V5; the sixth, a stage with
// feedback round it and a gain near 1, is left out. Cathodes, plate loads and
// grid sources as printed. `hot`: the second cathode's 22 uF is in.
CascadeChannel razor_channel(const Fitted& f, double gain_cap_f, bool hot) {
    struct Valve {
        double r_cathode, r_plate, r_source;
        bool bypassed;
        double cathode_f, coupling_f;
    };
    const Valve valve[kStages] = {{1.82e3, 220e3, 68e3, true, 1e-6, 100e-9},
                                  {1.82e3, 100e3, 470e3, true, hot ? 23e-6 : 1e-6, 22e-9},
                                  {39e3, 100e3, 470e3, false, 0.0, 22e-9},
                                  {1.82e3, 220e3, 220e3, true, 1e-6, 22e-9},
                                  {2.2e3, 220e3, 100e3, false, 0.0, 22e-9}};
    CascadeChannel c;
    for (const Valve& v : valve) {
        StageSpec s = cascade_stage(v.r_cathode, 0.0, 0.0, 0.0, v.r_source, v.bypassed);
        s.r_plate = v.r_plate;
        c.cathode_f[c.stages] = v.cathode_f;
        c.coupling_f[c.stages] = v.coupling_f;
        add(c, s);
    }
    // Treble, bass, middle, slope, then 570 pF, 22 nF, 22 nF.
    c.stack = {250e3, 1e6, 50e3, 47e3, 570e-12, 22e-9, 22e-9};
    c.stack_after = kStages - 1;
    c.gain_cap_f = gain_cap_f;
    apply(c, f);
    return c;
}

}  // namespace

HeadSpec razor_voice(const HeadSwitches& s) {
    const bool lead = s.channel >= 1;
    CascadeChannel c = lead       ? razor_channel(kLead, 6e-9, true)
                       : s.crunch ? razor_channel(kCrunch, 4.1304e-9, true)
                                  : razor_channel(kClean, 2.5571e-9, false);
    c.power = beam_tetrodes();
    c.presence_hz = lead       ? 3742.2
                    : s.crunch ? 3500.0
                               : 3500.1;
    c.knobs.gain = knob(lead ? HeadKnob::Gain2 : HeadKnob::Gain);
    c.knobs.master = knob(lead ? HeadKnob::Master2 : HeadKnob::Master);
    if (!lead) {
        c.knobs.bright = knob(HeadKnob::Bright);
        c.bright_cap_f = 1e-9;
    }
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    if (!lead && !s.crunch) c.oversample = 2, c.up_share = 0.38;
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    c.knobs.depth = knob(HeadKnob::Depth);
    const HeadSpec printed = razor(s);
    power_end(c, printed.power, inverter_pair(420.0), 4.55, kLargeCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
