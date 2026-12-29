// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head played as a cascade of gain stages (ADR-0417 amendment 2): every
// valve a static curve solved from its device law (valve_curves.h), with the
// coupling and plate networks between them as filters. Data only; cascade_amp.h
// plays it.
#pragma once

#include <cstdint>

#include "../voice_spec.h"
#include "sonora/dsp/tone_stack.h"

namespace sonora::native::amp {

constexpr std::uint32_t kMaxCascadeStages = 5;
constexpr std::uint32_t kNoStage = kMaxCascadeStages;

struct CascadeChannel {
    std::uint32_t stages;
    // In StageSpec, high_pass_hz is the coupling network before the valve,
    // low_pass_hz its Miller and plate capacitance, divider what follows.
    StageSpec stage[kMaxCascadeStages];
    std::uint32_t boost_at;    // the stage only "boost" puts in, or kNoStage
    std::uint32_t stack_after; // the tone stack follows this stage
    std::uint32_t gain_after;  // and the Gain pot this one (after the stack, if both)
    dsp::ToneStackCircuit stack;
    double gain_at_noon;       // volts per volt of the Gain pot's network at 5
    double drive_at_noon;      // volts per volt from the preamp to the power grids, Master at 5
    double snub_hz;            // second order, ahead of the power stage: the plate snubbers
    double body_hz, body_db;   // a bell ahead of the power stage (voicing)
};

struct CascadeSpec {
    const CascadeChannel* voicing = nullptr;  // null: not a cascade head
    std::uint32_t channel = 0;
    bool boost = false, half_power = false;
};

}  // namespace sonora::native::amp
