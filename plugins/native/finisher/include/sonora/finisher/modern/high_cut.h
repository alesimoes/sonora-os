// SPDX-License-Identifier: GPL-3.0-or-later
//
// The high cut (ADR-0356 section 19; plan finisher.role_rack 11h, 5.1-5.2):
// one class for the Master's Air stage and the Track's tail. Params
// `hicut_hz` (4-22 kHz, 22 kHz = off) and `hicut_slope` (12/24/48 dB/oct).
//
// Contract slice (PR B): the stage is inert. process() returns without
// touching the buffer for every value, so the plug-in renders as before. PR
// C designs the Butterworth cascade (1/2/4 SVF sections), ramps it from the
// identity over 20 ms, and keeps the rule this header fixes: a settled
// neutral ask (off) is not run, bit-identical. IIR only: latency 0 always.
//
// Real time: nothing allocates after prepare().
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr float kHighCutOffHz = 22000.0f;  // the top of the range reads "Off"

enum class HighCutSlope : std::uint32_t { Db12 = 0, Db24 = 1, Db48 = 2 };

struct HighCutAsk {
    float hz = kHighCutOffHz;
    HighCutSlope slope = HighCutSlope::Db24;
};

// Off: at (or above) the top of the range, or not a number. The slope does
// not matter when the cut is off.
bool high_cut_neutral(const HighCutAsk& ask) noexcept SONORA_RT;

class HighCutStage {
public:
    // Control thread. False with no channels or no sample rate.
    bool prepare(double sample_rate, std::uint32_t channels) noexcept;
    void reset() noexcept SONORA_RT;
    // Audio thread, in place.
    void process(float* const* io, std::uint32_t frames, const HighCutAsk& ask) noexcept SONORA_RT;

private:
    double rate_ = 0.0;
    std::uint32_t channels_ = 0;
};

}  // namespace sonora::finisher::modern
