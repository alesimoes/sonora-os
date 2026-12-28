// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cutoff's envelope: a peak follower on the larger of the channels (one
// cutoff for both, so the image holds), scaled by the sensitivity and held to
// 0 .. 1. "Smooth" swells and lets go slowly, "fast" tracks each hit.
#pragma once

#include <cmath>

#include "sonora/rt.h"

namespace sonora::native::ladder {

class Envelope {
public:
    void prepare(double rate) noexcept {
        const double attack[2] = {0.015, 0.001}, release[2] = {0.250, 0.060};
        for (int m = 0; m < 2; ++m) {
            attack_[m] = std::exp(-1.0 / (attack[m] * rate));
            release_[m] = std::exp(-1.0 / (release[m] * rate));
        }
    }
    void reset() noexcept SONORA_RT { y_ = 0.0; }
    // `peak` is |x| of this sample; `mode` 0 smooth, 1 fast.
    double tick(double peak, int mode) noexcept SONORA_RT {
        const double a = peak > y_ ? attack_[mode] : release_[mode];
        y_ = a * y_ + (1.0 - a) * peak;
        return y_;
    }

private:
    double attack_[2] = {0.0, 0.0}, release_[2] = {0.0, 0.0};
    double y_ = 0.0;
};

}  // namespace sonora::native::ladder
