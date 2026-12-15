// SPDX-License-Identifier: GPL-3.0-or-later
#include "sub_osc.h"

#include <cmath>

namespace sonora::native {

namespace {
constexpr double kTwoPi = 6.283185307179586;
constexpr double kGlideTau = 0.005;
}  // namespace

void SubOsc::prepare(double sample_rate) noexcept {
    a_ = 1.0 - std::exp(-1.0 / (kGlideTau * sample_rate));
    reset();
}

void SubOsc::reset() noexcept {
    phase_ = inc_ = target_ = corr_step_ = 0.0;
    corr_left_ = 0;
    running_ = false;
}

void SubOsc::lock_to(double age, double period) noexcept {
    target_ = 1.0 / period;
    const double expected = (age - 1.0) * target_;
    if (!running_) {
        phase_ = expected - std::floor(expected);
        inc_ = target_;
        running_ = true;
        return;
    }
    double err = phase_ - expected;
    err -= std::floor(err + 0.5);  // wrapped to [-0.5, 0.5)
    corr_left_ = static_cast<int>(period) > 1 ? static_cast<int>(period) : 1;
    corr_step_ = -err / corr_left_;
}

double SubOsc::tick() noexcept {
    if (!running_) return 0.0;
    inc_ += a_ * (target_ - inc_);
    phase_ += inc_;
    if (corr_left_ > 0) {
        phase_ += corr_step_;
        --corr_left_;
    }
    phase_ -= std::floor(phase_);
    return std::sin(kTwoPi * phase_);
}

}  // namespace sonora::native
