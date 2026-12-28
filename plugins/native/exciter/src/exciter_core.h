// SPDX-License-Identifier: GPL-3.0-or-later
//
// The side chain of AS Exciter, run at the oversampled rate: for each channel
// a high path (high-pass, curve, high-pass) and a low path (low-pass, curve,
// high-pass, low-pass). It returns only what is added to the signal.
#pragma once

#include <cstdint>

#include "sonora/dsp/adaa.h"
#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::exciter {

constexpr std::uint32_t kMaxChannels = 2;

// Drive and level of one side for one base-rate sample.
struct SideGain {
    double drive = 1.0;  // linear gain into the curve
    double level = 0.0;  // Mix over the drive normalisation
};

// Drive and mix in percent to the gains the curve uses.
SideGain side_gain(double drive_percent, double mix_percent) noexcept SONORA_RT;

// First-order ADAA averages two neighbouring samples: |H| = cos(w/2), 3 dB
// down at a quarter of the rate it runs at (12 kHz at 48 kHz with no
// oversampling, the default). This is the inverse of that average with its pole
// moved in from the unit circle, so it adds no latency and cannot ring at
// Nyquist; the two together are within 0.1 dB at a quarter of the rate.
class AverageInverse {
public:
    void reset() noexcept SONORA_RT { y_ = 0.0; }
    double tick(double x) noexcept SONORA_RT { return y_ = (1.0 + kPole) * x - kPole * y_; }

private:
    static constexpr double kPole = 0.75;
    double y_ = 0.0;
};

class SideChain {
public:
    // Not real-time: tabulates the curve.
    bool prepare(double rate) noexcept;
    void reset() noexcept SONORA_RT;
    // Moves the filters to new tunings over `samples` oversampled samples
    // (0: at once).
    void tune(double high_hz, double low_hz, std::uint32_t samples) noexcept SONORA_RT;
    // One oversampled sample of every channel, x in place: in, the input; out,
    // what the two sides add.
    void tick(double* const* x, std::uint32_t at, std::uint32_t channels, const SideGain& high,
              const SideGain& low) noexcept SONORA_RT;

private:
    struct Channel {
        dsp::SvfState high_pre, high_post, low_pre, low_dc, low_post;
        dsp::ValveCurve high_curve, low_curve;
        AverageInverse high_flat;  // the low side ends under 1 kHz: nothing to undo
    };
    double shape(dsp::ValveCurve& curve, double x, const SideGain& g) const noexcept SONORA_RT;

    double rate_ = 48000.0;
    double rest_ = 0.0;  // the curve's value at the bias, so silence stays silence
    double high_hz_ = 0.0, low_hz_ = 0.0;
    dsp::SvfRamp high_pre_, high_post_, low_pre_, low_dc_, low_post_;
    Channel ch_[kMaxChannels];
};

}  // namespace sonora::native::exciter
