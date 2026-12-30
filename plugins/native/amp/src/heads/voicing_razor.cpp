// SPDX-License-Identifier: GPL-3.0-or-later
//
// Razor as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (razor.cpp): five of its stages with
// their cathode and plate resistors (the 39k cold one unbypassed), a series
// network ahead of the Gain pot, a capacitor across the pot, and its stack
// after the last stage. The other figures, the two networks' values among
// them, are fitted so that level and band balance stay near that circuit's
// renders through the same cabinet; none is a circuit claim.
//
// An earlier voicing was a generic four-stage template: no series network, an
// 8.2k cold stage for the printed 39k, one gain stage fewer, couplings of 90 to
// 260 Hz, an 8 dB bell at 140 Hz and a catalogue stack. On the lead channel it
// was 4 to 5 dB short below 120 Hz and 10 to 12 dB dark above 6 kHz of the
// circuit; on the rhythm channel up to 31 dB dark with the Gain low.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

constexpr std::uint32_t kStages = 5;

// What is fitted, per channel. Hz, shares of the signal, volts per volt, dB.
struct RazorFit {
    double coupling_hz[kStages];
    double roll_off_hz[kStages];
    double divider[kStages];
    double lift_hz, lift_floor;
    double gain_cap_f;
    double gain_at_noon, drive_at_noon;
    double snub_hz;
    double body_hz, body_db;
    double scoop_hz, scoop_db;
    double bright_max;  // the rhythm channel's switch
};

constexpr RazorFit kLead = {{5.423, 16.6, 14.5, 13.44, 5.368},
                            {29.21e3, 4323.0, 1016.0, 2000.0, 22.91e3},
                            {0.06161, 0.2463, 0.3907, 0.02399, 0.2684},
                            296.8, 0.2224, 2.892e-9, 0.818, 1.74, 11.6e3, 103.0, 8.21, 8964.0, 11.9, 1.02};
constexpr RazorFit kCrunch = {{4.74, 3.005, 3.439, 6.479, 3.115},
                              {2925.0, 1114.0, 1394.0, 1186.0, 18.44e3},
                              {0.07341, 0.4383, 0.5136, 0.02337, 0.01118},
                              351.9, 0.2847, 3e-9, 0.2082, 0.2833, 19.03e3, 103.6, 9.45, 8474.0, 11.9, 4.0};
constexpr RazorFit kClean = {{3.469, 3.366, 3.708, 3.0, 3.759},
                             {1547.0, 1374.0, 2341.0, 1609.0, 33.82e3},
                             {0.03125, 0.3206, 0.6033, 0.08903, 0.009052},
                             372.4, 0.2832, 3e-9, 0.1076, 0.8937, 9766.0, 137.8, 8.1, 8487.0, 10.8, 1.04};

// V1, the Gain pot, V2, the cold clipper, V4 and V5; the sixth, a stage with
// feedback round it and a gain near 1, is left out. Cathodes, plate loads and
// grid sources as printed.
CascadeChannel razor_channel(const RazorFit& f) {
    struct Valve {
        double r_cathode, r_plate, r_source;
        bool bypassed;
    };
    constexpr Valve kValve[kStages] = {{1.82e3, 220e3, 68e3, true},
                                       {1.82e3, 100e3, 470e3, true},
                                       {39e3, 100e3, 470e3, false},
                                       {1.82e3, 220e3, 220e3, true},
                                       {2.2e3, 220e3, 100e3, false}};
    CascadeChannel c;
    for (std::uint32_t k = 0; k < kStages; ++k) {
        StageSpec s = cascade_stage(kValve[k].r_cathode, f.coupling_hz[k], f.roll_off_hz[k], f.divider[k],
                                    kValve[k].r_source, kValve[k].bypassed);
        s.r_plate = kValve[k].r_plate;
        add(c, s);
    }
    // Treble, bass, middle, slope, then 570 pF, 22 nF, 22 nF.
    c.stack = {250e3, 1e6, 50e3, 47e3, 570e-12, 22e-9, 22e-9};
    c.stack_after = kStages - 1;
    c.lift_hz = f.lift_hz;
    c.lift_floor = f.lift_floor;
    c.gain_cap_f = f.gain_cap_f;
    c.gain_at_noon = f.gain_at_noon;
    c.drive_at_noon = f.drive_at_noon;
    c.snub_hz = f.snub_hz;
    c.body_hz = f.body_hz;
    c.body_db = f.body_db;
    c.scoop_hz = f.scoop_hz;
    c.scoop_db = f.scoop_db;
    c.bright_max = f.bright_max;
    return c;
}

}  // namespace

HeadSpec razor_voice(const HeadSwitches& s) {
    const bool lead = s.channel >= 1;
    CascadeChannel c = razor_channel(lead ? kLead : s.crunch ? kCrunch : kClean);
    c.power = beam_tetrodes(0.10);
    c.presence_hz = 3500.0;
    c.knobs.gain = knob(lead ? HeadKnob::Gain2 : HeadKnob::Gain);
    c.knobs.master = knob(lead ? HeadKnob::Master2 : HeadKnob::Master);
    if (!lead) c.knobs.bright = knob(HeadKnob::Bright);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    c.knobs.depth = knob(HeadKnob::Depth);
    return played(c, razor(s));
}

}  // namespace sonora::native::amp
