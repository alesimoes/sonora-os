// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bulwark: three channels, a high-gain head for tight, heavy tones. A cascade
// head (cascade.h, ADR-0417 amendment 2): the stages are resistance-loaded
// triodes solved from their law, the filters between them the coupling,
// Miller and plate networks that make such an amplifier thick instead of
// fizzy. No drawing is published: every value is ours.
//
//   clean:  input -> stack, gain -> recovery -> snubber -> power pair
//   rhythm: input -> gain -> second -> [boost] -> cold clipper -> third
//   lead:     -> stack -> snubber -> master -> power pair
//
// Rhythm and lead share one tone stack. The boost stage is theirs only.
//
// How the free figures were set, against the cascade's own renders: each
// coupling high-pass keeps the lows, a recording's mains hum among them, out
// of the next grid (the bell after the preamp gives the weight back), each plate
// low-pass and the snubber keep a later stage from squaring up hiss (no
// fizz), and the dividers leave the first stages clean at a soft pick, so the
// playing level still changes what comes out.
#include <algorithm>

#include "heads.h"

namespace sonora::native::amp {

namespace {

// supply, plate, cathode, bypassed, grid source; coupling Hz, plate Hz, divider.
constexpr CascadeChannel kClean = {
    2,
    {{300.0, 100e3, 1.5e3, true, 34e3, 30.0, 14e3, 1.0}, {300.0, 100e3, 1.5e3, true, 220e3, 30.0, 12e3, 0.5}},
    kNoStage, 0, 0,
    {250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9},
    0.16, 1.2, 9000.0, 130.0, 6.0,
};

constexpr dsp::ToneStackCircuit kDriveStack = {250e3, 1e6, 25e3, 47e3, 500e-12, 22e-9, 22e-9};

constexpr CascadeChannel kRhythm = {
    5,
    {{320.0, 100e3, 1.8e3, true, 68e3, 70.0, 10e3, 0.09},
     {300.0, 100e3, 1.8e3, true, 220e3, 200.0, 7e3, 0.035},
     {300.0, 100e3, 1.8e3, true, 220e3, 200.0, 7e3, 0.035},
     {300.0, 100e3, 8.2e3, false, 470e3, 80.0, 6e3, 0.22},
     {300.0, 100e3, 1.5e3, true, 220e3, 30.0, 7e3, 0.8}},
    2, 4, 0,
    kDriveStack,
    0.2, 1.1, 3800.0, 130.0, 10.0,
};

constexpr CascadeChannel kLead = {
    5,
    {{320.0, 100e3, 1.5e3, true, 68e3, 70.0, 10e3, 0.09},
     {300.0, 100e3, 1.8e3, true, 220e3, 200.0, 7e3, 0.035},
     {300.0, 100e3, 1.8e3, true, 220e3, 200.0, 7e3, 0.035},
     {300.0, 100e3, 8.2e3, false, 470e3, 80.0, 6e3, 0.22},
     {300.0, 100e3, 1.5e3, true, 220e3, 30.0, 7e3, 0.8}},
    2, 4, 0,
    kDriveStack,
    0.18, 1.1, 3600.0, 130.0, 10.0,
};

}  // namespace

HeadSpec bulwark(const HeadSwitches& s) {
    HeadSpec h;
    h.cascade.channel = std::min<std::uint32_t>(s.channel, 2);
    h.cascade.voicing = h.cascade.channel == 0 ? &kClean : h.cascade.channel == 1 ? &kRhythm : &kLead;
    h.cascade.boost = h.cascade.channel > 0 && s.boost;
    h.cascade.half_power = s.half_power;
    h.power.load.nominal_ohms = dsp::assumed(16);
    return h;
}

}  // namespace sonora::native::amp
