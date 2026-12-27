// SPDX-License-Identifier: GPL-3.0-or-later
//
// What makes one amplifier voice (ADR-0392): component values, not code.
// voice_spec.cpp has the table, voice_engine.h what runs it.
//
// The circuits are ours, in the classes the names stand for. The tone-stack
// sets are the four common value sets of that network; the valve laws are
// the published ones of common/dsp (triode.h, pentode.h). Where a figure
// here is a voicing choice and not a component, its comment says so.
#pragma once

#include <cstdint>

#include "sonora/dsp/pentode.h"
#include "sonora/dsp/tone_stack.h"

namespace sonora::native::amp {

constexpr std::uint32_t kMaxPreampStages = 4;

// One resistance-loaded triode stage and the coupling network before it.
struct StageSpec {
    double supply_v;
    double r_plate;
    double r_cathode;
    bool bypassed;    // a capacitor across the cathode resistor: full gain
    double r_source;  // in series with the grid: what grid current works against
    double high_pass_hz, low_pass_hz;  // the coupling capacitor, and the grid's Miller pole
    double divider;   // the network between this plate and what follows
};

// A push-pull pair into its transformer, at fixed bias.
struct PowerSpec {
    dsp::PentodeDevice device;
    double supply_v;  // plates and screens
    double bias_v;
    double r_plate_to_plate;
    double sag;  // the share of the supply lost at full output with SAG at 100 %
};

struct VoiceSpec {
    std::uint32_t stages;
    StageSpec stage[kMaxPreampStages];
    dsp::ToneStackCircuit stack;
    // The stack right after the first stage, before Gain (a clean amplifier),
    // or after the last one (its distortion is shaped, not fed, by the tone
    // controls). The same values make different amplifiers.
    bool stack_first;
    double gain_at_noon;   // volts per volt of the Gain pot's network at 5
    double drive_at_noon;  // volts per volt from the stack to the power grids, Master at 5
    PowerSpec power;
};

// The "voice" parameter's choices. 0 is the capture player of amp.h.
constexpr std::uint32_t kVoiceCount = 4;
const VoiceSpec& voice_spec(std::uint32_t voice) noexcept;  // 1 to kVoiceCount

}  // namespace sonora::native::amp
