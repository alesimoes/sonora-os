// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head played as a cascade of gain stages (ADR-0417 amendment 2): every
// valve a static curve solved from its device law (valve_curves.h), with the
// coupling and plate networks between them as filters. Data only: a head's
// function fills it from its switches, cascade_amp.h plays it.
#pragma once

#include <cstdint>

#include "../valve_curves.h"
#include "../voice_spec.h"
#include "sonora/dsp/tone_stack.h"

namespace sonora::native::amp {

constexpr std::uint32_t kMaxCascadeStages = 5;
constexpr std::uint32_t kNoStage = kMaxCascadeStages;
constexpr std::uint8_t kNoKnob = 255;

// What the power end does beyond its static load line (power_amp.h), from the
// head's printed circuit and its transformer. `on` false: the load line alone.
struct CascadePower {
    bool on = false;
    InverterSpec inverter;
    double grid_r = 0.0, coupling_f = 0.0, leak_ohms = 0.0;  // coupling 0: no blocking
    double pairs = 1.0;  // push-pull pairs; r_plate_to_plate is one pair's
    double rail_ohms = 0.0, reservoir_f = 0.0, screen_ohms = 0.0;  // screen: per valve
    double cathode_ohms = 0.0, cathode_f = 0.0;  // 0: fixed bias
    // What a valve's screen current rises by at full drive, averaged, A.
    double screen_full_a = 0.0;
    // And a cathode-biased pair's current rise at full drive, averaged, A.
    double cathode_full_a = 0.0;
    double primary_h = 0.0;     // 0: a 30 Hz corner, no core
    double saturation_hz = 0.0;  // where a full-power sine reaches the core's knee
};

// The HeadKnob (head_spec.h) each control of a channel is; kNoKnob: the panel
// has none and the engine does not read it.
struct CascadeKnobs {
    std::uint8_t gain = kNoKnob, gain2 = kNoKnob, bass = kNoKnob, middle = kNoKnob, treble = kNoKnob,
                 presence = kNoKnob, master = kNoKnob, depth = kNoKnob, cut = kNoKnob, bright = kNoKnob;
};

struct CascadeChannel {
    std::uint32_t stages = 0;
    // In StageSpec, high_pass_hz is the coupling network before the valve,
    // low_pass_hz its Miller and plate capacitance, divider what follows.
    StageSpec stage[kMaxCascadeStages] = {};
    std::uint32_t stack_after = 0;  // the tone stack follows this stage
    std::uint32_t gain_after = 0;   // and the Gain pot this one (after the stack, if both)
    std::uint32_t gain2_after = kNoStage;
    // The two pots are two channels side by side, the first bright, mixed into
    // the next grid ("jumpered"), not one after the other.
    bool jumpered = false;
    // With `jumpered`: the bright channel's own printed cathode R // C, which
    // the other channel's large capacitor does not share, so it sits on the
    // bright path alone. 0: none.
    double jumper_cathode_f = 0.0, jumper_r_cathode = 0.0;
    // What a printed Gain pot has round it. With `jumpered` it is the first
    // pot's, in place of the fixed lift of the bright channel. A capacitor
    // from its top to its wiper lets treble past a pot turned down: with the
    // wiper at share `a` of the track, (a + sT) / (1 + sT), T = R C a (1 - a).
    double gain_cap_f = 0.0;  // 0: none
    // A printed Bright switch that puts its capacitor across the Gain pot: the
    // same law as gain_cap_f, faded in while the switch is on, and in place of
    // the `bright_max` lift. 0: none.
    double bright_cap_f = 0.0;
    // What the Bright switch lifts past the Gain pot at 0 (none at 10), over
    // the signal: 2.5 is +11 dB of treble.
    double bright_max = 2.5;
    // For a channel whose clipping aliases at the engine's 4x (2x at 96 kHz):
    // the factor is this many times higher, and `up_share` of the first
    // half-band's up-sampling taps stay there, the rest sharpening the
    // decimator (oversampling.h). The latency is that of 1 and 1.
    std::uint32_t oversample = 1;  // 1, 2 or 4
    double up_share = 1.0;
    // And the series network ahead of it: `lift_floor` of the signal at DC,
    // all of it well above `lift_hz`, where the series capacitor takes over.
    double lift_hz = 0.0, lift_floor = 1.0;  // floor 1: none
    // A printed cathode capacitor that bypasses its resistor only up the band
    // (StageSpec::bypassed stays true): the stage has the unbypassed gain
    // below 1 / (2 pi Rk Ck) and the full gain well above it over the floor.
    // Both figures come from the circuit. Ahead of the curve; 0: a bypass
    // that reaches the whole band.
    double cathode_f[kMaxCascadeStages] = {};
    // Grid blocking: the printed coupling capacitor ahead of this grid, which
    // the grid's current charges through StageSpec::r_source, moving the bias
    // toward cut-off until the leak (high_pass_hz) lets it go. 0: none.
    double coupling_f[kMaxCascadeStages] = {};
    // Printed series R // C networks between stages: after stage k, the same
    // shape as the lift above. Floor 1: none.
    double shelf_hz[kMaxCascadeStages] = {};
    double shelf_floor[kMaxCascadeStages] = {1.0, 1.0, 1.0, 1.0, 1.0};
    // Where a panel with no Middle knob leaves the stack's middle resistance,
    // 0 to 1 of r_mid; and a printed logarithmic Treble pot.
    double middle_fixed = 0.5;
    bool treble_log = false;
    // Eco's own factor over the usual, for a head that aliases at it.
    std::uint32_t eco_oversample = 1;  // 1, 2 or 4
    dsp::ToneStackCircuit stack;
    double gain_at_noon = 0.2;   // volts per volt of the Gain pot's network at 5
    double drive_at_noon = 1.0;  // volts per volt from the preamp to the power grids, Master at 5
    double snub_hz = 4000.0;     // second order, ahead of the power stage: the plate snubbers
    double body_hz = 130.0, body_db = 0.0;    // a bell ahead of the power stage
    double scoop_hz = 500.0, scoop_db = 0.0;  // another, for a notch switch
    double presence_hz = 3000.0, presence_step_db = 0.6;  // per division from noon
    double depth_hz = 110.0, depth_step_db = 1.0;
    PowerSpec power = {};  // sag is not read: the supply's drop is solved (power_amp.h)
    CascadePower parts;
    // The amplifier's output resistance over the speaker's nominal: about 1
    // with a feedback loop, several without.
    double output_ohms = 1.0;
    CascadeKnobs knobs;
};

// One resistance-loaded stage on a 300 V supply with a 100k plate load.
constexpr StageSpec cascade_stage(double r_cathode, double coupling_hz, double plate_hz, double divider,
                                  double r_source = 220e3, bool bypassed = true) noexcept {
    return {300.0, 100e3, r_cathode, bypassed, r_source, coupling_hz, plate_hz, divider};
}

struct CascadeSpec {
    bool on = false;  // false: not a cascade head
    CascadeChannel voicing;
};

}  // namespace sonora::native::amp
