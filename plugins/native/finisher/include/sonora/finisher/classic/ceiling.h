// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's output ceiling: a channel-linked, look-ahead TRUE-peak gain,
// the chain's last stage (ADR-0356 decision 2). What the stages above lift
// (up to 8 dB in a band) cannot leave over the ceiling in dBTP, which is
// what a loudness meter and a codec read, not the sample peak.
//
// Method: common/dsp's LookaheadLimiter. Its detector is a 4x polyphase
// interpolator (Kaiser-windowed sinc, ITU-R BS.1770-4 Annex 2's scheme with a
// longer filter than the 48-tap minimum the annex allows, and each local
// maximum of the 4x points refined by a sinusoidal fit, so near-Nyquist peaks
// between the points are read too), and its gain is the arithmetic of a
// sliding minimum over the look-ahead and two moving averages: the gain
// applied to a sample is at or below that sample's need, by construction
// (limiter.h). The ceiling is a safety net with a 100 ms release, not a
// mastering limiter (ADR-0011 3.2 still gives that role to the limiter).
//
// Latency: the look-ahead plus the interpolator's delay, exactly
// `latency()`, whether the ceiling is on or off (off is a ceiling no sample
// reaches, so the audio is only delayed and never moves).
#pragma once

#include <cstdint>

#include "sonora/dsp/limiter.h"
#include "sonora/rt.h"

namespace sonora::finisher {

class Ceiling {
public:
    // Taps per phase of the 4x detector. 48 (a 193-tap prototype) reads the
    // band-limited stress set inside 0.1 dB of a 16x reference
    // (tests/test_ceiling.cpp); the limiter's 96 would double the cost.
    static constexpr std::uint32_t kDetectorTaps = 48;

    // Allocates. False for no channels, too many, or a look-ahead too short
    // for the gain path.
    bool prepare(double rate, std::uint32_t channels, std::uint32_t lookahead, double release_seconds);
    void reset() noexcept SONORA_RT {
        limiter_.reset();
        min_gain_db_ = 0.0;
    }
    std::uint32_t latency() const noexcept { return limiter_.latency(); }
    // Linear true-peak value. A value no peak reaches makes the stage a
    // pure delay.
    void set_ceiling(double linear) noexcept SONORA_RT { limiter_.set_ceiling(linear); }
    // In place.
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    // Deepest gain reduction since the last call, dB >= 0.
    double take_reduction_db() noexcept SONORA_RT;
    static constexpr double kMaxReductionDb = 60.0;

private:
    dsp::LookaheadLimiter limiter_;
    double min_gain_db_ = 0.0;  // <= 0, deepest since the last take
};

}  // namespace sonora::finisher
