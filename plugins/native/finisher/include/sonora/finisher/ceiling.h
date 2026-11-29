// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's output ceiling: a channel-linked, look-ahead, sample-peak
// gain. It exists so that what the stages above lift (up to 8 dB in a band)
// cannot leave over the level the mastering limiter before the Finisher
// set; it is a safety net, not the limiter.
//
// The gain path is common/dsp's LookaheadGain (limiter.h: a sliding minimum
// of the per-sample need over the look-ahead, a release, two cascaded
// moving averages), whose guarantee is arithmetic: the gain applied to a
// sample is at or below that sample's need. Sample peak, not true peak:
// the interpolating detector of dsp::LookaheadLimiter costs 96 taps on four
// phases per sample, more than the rest of the Finisher together, and the
// true-peak ceiling of a master is the limiter's job (ADR-0011 3.2).
//
// Latency: exactly the look-ahead, whether the ceiling is on or off.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/limiter.h"
#include "sonora/rt.h"

namespace sonora::finisher {

class Ceiling {
public:
    // The target sits this far under the set ceiling: it covers the
    // rounding of the gain path's running sums and of the float output.
    static constexpr double kSafetyGain = 0.9942600739529567;  // 10^(-0.05/20)

    // Allocates. False for no channels or a look-ahead under 8 samples.
    bool prepare(double rate, std::uint32_t channels, std::uint32_t lookahead, double release_seconds);
    void reset() noexcept SONORA_RT;
    std::uint32_t latency() const noexcept { return lookahead_; }
    // Linear. A value no sample reaches makes the stage a pure delay.
    void set_ceiling(double linear) noexcept SONORA_RT { ceiling_ = linear; }
    // In place.
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    // Deepest gain reduction since the last call, dB >= 0.
    double take_reduction_db() noexcept SONORA_RT;

private:
    std::uint32_t channels_ = 0, lookahead_ = 0, pos_ = 0;
    double ceiling_ = 1.0;
    double min_gain_ = 1.0;
    dsp::LookaheadGain gain_;
    std::vector<float> delay_;  // channels x (lookahead + 1)
};

}  // namespace sonora::finisher
