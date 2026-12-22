// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Air stage (ADR-0356 section 19; plan finisher.role_rack 11h,
// 5.1), Modern only, right after Tone:
//
//   in -> high shelf (`air_hz`, Q 0.707, `air` dB) -> high cut -> out
//
// `air` -12..+6 dB (default 0), `air_hz` 4-16 kHz (default 12 kHz); the high
// cut is high_cut.h's, owned here.
//
// Contract slice (PR B): inert, process() touches nothing for any value. PR
// C designs the matched shelf (Vicanek 2016, dsp/biquad.h) run as a
// trapezoidal SVF (Simper 2013) as tone.h does, ramped over 20 ms, and keeps
// the rule fixed here: a settled neutral ask (air 0 and the cut off) runs
// nothing, bit-identical. IIR only: latency 0 for every value.
//
// Real time: nothing allocates after prepare().
#pragma once

#include <cstdint>

#include "sonora/finisher/modern/high_cut.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kAirDefaultHz = 12000.0f;

struct AirAsk {
    float db = 0.0f;
    float hz = kAirDefaultHz;
    HighCutAsk cut;
};

// Air 0 dB (or not a number) and the cut off. The corner does not matter at 0 dB.
bool air_neutral(const AirAsk& ask) noexcept SONORA_RT;

class AirStage {
public:
    bool prepare(double sample_rate, std::uint32_t channels) noexcept;
    void reset() noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames, const AirAsk& ask) noexcept SONORA_RT;

private:
    double rate_ = 0.0;
    std::uint32_t channels_ = 0;
    HighCutStage cut_;
};

}  // namespace sonora::finisher::modern
