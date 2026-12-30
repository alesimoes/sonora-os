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
#include "sonora/dsp/power_tubes.h"

namespace sonora::native::amp {

namespace {

constexpr dsp::ToneStackCircuit kCleanStack = {250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9};
constexpr dsp::ToneStackCircuit kDriveStack = {250e3, 1e6, 25e3, 47e3, 500e-12, 22e-9, 22e-9};
constexpr StageSpec kBoost = cascade_stage(1.8e3, 200.0, 7e3, 0.035);

CascadeChannel clean() {
    CascadeChannel c;
    c.stages = 2;
    c.stage[0] = cascade_stage(1.5e3, 30.0, 14e3, 1.0, 34e3);
    c.stage[1] = cascade_stage(1.5e3, 30.0, 12e3, 0.5);
    c.stack = kCleanStack;
    c.gain_at_noon = 0.16;
    c.drive_at_noon = 1.2;
    c.snub_hz = 9000.0;
    c.body_db = 6.0;
    return c;
}

// Input, second, [boost], cold clipper, third.
CascadeChannel drive(bool lead, bool boost) {
    CascadeChannel c;
    c.stage[c.stages++] = cascade_stage(lead ? 1.5e3 : 1.8e3, 70.0, 10e3, 0.09, 68e3);
    c.stage[c.stages++] = cascade_stage(1.8e3, 200.0, 7e3, 0.035);
    if (boost) c.stage[c.stages++] = kBoost;
    c.stage[c.stages++] = cascade_stage(8.2e3, 80.0, 6e3, 0.22, 470e3, false);
    c.stage[c.stages++] = cascade_stage(1.5e3, 30.0, 7e3, 0.8);
    c.stack = kDriveStack;
    c.stack_after = c.stages - 1;
    c.gain_at_noon = lead ? 0.18 : 0.2;
    c.drive_at_noon = 1.1;
    c.snub_hz = lead ? 3600.0 : 3800.0;
    c.body_db = 10.0;
    return c;
}

}  // namespace

HeadSpec bulwark(const HeadSwitches& s) {
    const std::uint32_t channel = std::min<std::uint32_t>(s.channel, 2);
    CascadeChannel c = channel == 0 ? clean() : drive(channel == 2, s.boost);
    // Two beam tetrodes a side of a 2.2k transformer are one of twice the load:
    // half power takes one a side out, and each then sees 2.2k.
    const dsp::PowerTube tube = dsp::tube_kt88();
    c.power = {tube.device, 480.0, -53.0, s.half_power ? 2200.0 : 4400.0, 0.0};
    // Our own power end: the usual long-tailed pair, 47n into 220k grids, a
    // silicon supply and a 100 W transformer (every value assumed).
    c.parts = {true, {400.0}, 46.5e3, 47e-9, 220e3, s.half_power ? 1.0 : 2.0, 80.0, 200e-6, 1e3, 0.0, 0.0,
               0.012, 0.0, 4.55, 40.0};
    // Rhythm's tone knobs are lead's too.
    const std::uint32_t bank = channel == 0 ? 0 : 1;
    c.knobs.gain = at(channel_knob(HeadKnob::Gain, channel));
    c.knobs.master = at(channel_knob(HeadKnob::Master, channel));
    c.knobs.bass = at(channel_knob(HeadKnob::Bass, bank));
    c.knobs.middle = at(channel_knob(HeadKnob::Middle, bank));
    c.knobs.treble = at(channel_knob(HeadKnob::Treble, bank));
    c.knobs.presence = at(HeadKnob::Presence);
    c.knobs.depth = at(HeadKnob::Depth);
    // Standard holds -70 dBc with the Master up: the clean channel needs 16x,
    // and the sharper decimator.
    c.oversample = channel == 0 ? 4 : 2;
    c.up_share = 0.2;
    HeadSpec h;
    h.cascade = {true, c};
    h.power.load.nominal_ohms = dsp::assumed(16);
    return h;
}

}  // namespace sonora::native::amp
