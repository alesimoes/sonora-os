// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass as a cascade (ADR-0417 amendment 3).
// The shape and the parts are the printed circuit's (brass.cpp): with Cascade
// on, three stages with their cathode resistors and 0.68 uF, the first Gain
// pot after the first and the second after the second, the stack after the
// third; off, two pots side by side, the bright channel with its cathode
// capacitor and the 5 nF across its pot. The grids charge their 22 nF. The
// figures of the Fitted tables are not circuit claims (voicing_fit.h).
#include "voicing.h"
#include "voicing_fit.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

// The printed stack (brass.cpp, inverter()).
constexpr dsp::ToneStackCircuit kBrassStack = {250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};
constexpr double kCathodeF = 0.68e-6, kCouplingF = 22e-9;

constexpr Fitted kCascaded = {{2.0, 60.854, 6.4522},
                              {60000.0, 59456.0, 2192.3},
                              {0.35417, 0.011575, 1.178},
                              5.4, 0.32958, 159.14, 0.63859, 700.0, 1.4564,
                              6390.1, 8.6474, 21278.0, 7793.7, 132.81, 4.4758};
constexpr Fitted kJumpered = {{2.0, 390.86},
                              {995.41, 973.42},
                              {0.74319, 0.02143},
                              0.58984, 0.18377, 262.05, 0.35412, 140.81, -9.9962,
                              971.15, -11.525, 9348.6, 4354.1, 130.96, 20.845};

CascadeChannel cascaded() {
    CascadeChannel c;
    const double r_cathode[3] = {2.7e3, 820.0, 820.0};
    for (std::uint32_t k = 0; k < 3; ++k) {
        c.cathode_f[k] = kCathodeF;
        c.coupling_f[k] = k == 0 ? 0.0 : kCouplingF;
        add(c, cascade_stage(r_cathode[k], 0.0, 0.0, 0.0, k == 0 ? 68e3 : 470e3));
    }
    c.gain_after = 0;
    c.gain2_after = 1;
    c.stack_after = 2;
    apply(c, kCascaded);
    c.power = big_pentodes();
    return c;
}

// Cascade off: two channels side by side, the first bright ("jumpered").
CascadeChannel jumpered() {
    CascadeChannel c;
    add(c, cascade_stage(1.08e3, 0.0, 0.0, 0.0, 68e3));
    c.cathode_f[1] = kCathodeF;
    c.coupling_f[1] = kCouplingF;
    add(c, cascade_stage(820.0, 0.0, 0.0, 0.0, 470e3));
    c.jumpered = true;
    // The bright channel's own cathode (2.7k with 0.68 uF; the other
    // channel's 250 uF reaches the whole band) and its pot's capacitor.
    c.jumper_r_cathode = 2.7e3;
    c.jumper_cathode_f = kCathodeF;
    c.gain_cap_f = 5e-9;
    c.stack_after = 1;
    apply(c, kJumpered);
    c.power = big_pentodes();
    return c;
}

}  // namespace

// No master: its Gain drives the power valves.
HeadSpec brass_voice(const HeadSwitches& s) {
    CascadeChannel c = s.cascade ? cascaded() : jumpered();
    c.stack = kBrassStack;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.gain2 = knob(HeadKnob::Gain2);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    // Standard holds -70 dBc at Gain and Master 2, 5 and 10 (the head's sound
    // test); Eco is the usual factor.
    c.oversample = 2;
    c.up_share = s.cascade ? 0.28 : 0.38;
    const HeadSpec printed = brass(s);
    power_end(c, printed.power, inverter_pair(400.0), 8.85, kLargeCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
