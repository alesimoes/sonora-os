// SPDX-License-Identifier: GPL-3.0-or-later
//
// The colour stage of one channel (ADR-0409): a static curve after the gain
// element. Both curves have unity slope at zero, so quiet material passes at
// its own level, and both are bounded.
// - Even: tanh shifted off centre by kBias, which bends one half of the wave
//   more than the other: mostly second harmonic (about 3.7 % at -6 dBFS peak,
//   under 1 % at -18, computed from the curve's second derivative). The DC the
//   asymmetry makes is removed by a 5 Hz one-pole high-pass.
// - Odd: tanh, third harmonic (about 3 % at -6 dBFS peak).
// `drive` pushes the level into the curve and takes it back, for the
// all-buttons position. No antiderivative anti-aliasing: standard and high
// quality oversample the stage, and eco says that it aliases.
#pragma once

#include <cmath>

#include "sonora/native/punch.h"
#include "sonora/rt.h"

namespace sonora::native::punch {

constexpr double kEvenBias = 0.15;
constexpr double kOddDrive = 1.2;
constexpr double kAllDrive = 2.0;
constexpr double kDcHz = 5.0;

class Colour {
public:
    void prepare(double sample_rate) noexcept {
        r_ = std::exp(-2.0 * 3.14159265358979323846 * kDcHz / sample_rate);
        rest_ = std::tanh(kEvenBias);
        norm_ = 1.0 / (1.0 - rest_ * rest_);
        reset();
    }
    void reset() noexcept { x1_ = y1_ = 0.0; }

    double process(double x, int mode, double drive) noexcept SONORA_RT {
        if (mode == kEven) {
            const double s = (std::tanh(drive * x + kEvenBias) - rest_) * norm_ / drive;
            const double y = s - x1_ + r_ * y1_;
            x1_ = s;
            y1_ = y;
            return y;
        }
        // The blocker starts from rest the next time "even" is chosen.
        x1_ = y1_ = 0.0;
        if (mode == kOdd) return std::tanh(kOddDrive * drive * x) / (kOddDrive * drive);
        return x;
    }

private:
    double r_ = 0.0, rest_ = 0.0, norm_ = 1.0, x1_ = 0.0, y1_ = 0.0;
};

}  // namespace sonora::native::punch
