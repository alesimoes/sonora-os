// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/drift_servo.h"

#include <algorithm>
#include <cmath>

namespace sonora::clock_domain {

DriftServo::DriftServo(const ServoConfig& config, uint32_t period)
    : period_(std::max<uint32_t>(period, 1)),
      bound_((config.max_ppm + config.headroom_ppm) * 1e-6),
      config_(config) {
    set_gains(config.bandwidth);
}

void DriftServo::set_gains(double bandwidth) noexcept {
    // The error moves by period x ratio error each period, so both gains are
    // per frame of period; ki = kp^2 / 4 per period is critical damping.
    kp_ = bandwidth / period_;
    ki_ = bandwidth * bandwidth / 4.0 / period_;
}

double DriftServo::update(double error) noexcept {
    if (state_ == LockState::Pinned || state_ == LockState::Gone) return ratio_;
    // Clamped integral: a follower past the bound must not wind up a ratio
    // that takes seconds to come back once it is in range again.
    integral_ = std::clamp(integral_ + ki_ * error, -bound_, bound_);
    const double offset = std::clamp(kp_ * error + integral_, -bound_, bound_);
    ratio_ = 1.0 + offset;
    at_bound_ = std::fabs(offset) >= bound_ ? at_bound_ + 1 : 0;
    track_lock(error);
    return ratio_;
}

void DriftServo::track_lock(double error) noexcept {
    mean_error_ += (error - mean_error_) / 32.0;
    if (state_ == LockState::Locked) {
        if (std::fabs(mean_error_) > config_.unlock_error || at_bound_ >= config_.unlock_bound_periods) release();
        return;
    }
    ++periods_;
    hold_ = std::fabs(mean_error_) <= config_.lock_tolerance ? hold_ + 1 : 0;
    if (periods_ >= config_.lock_min_periods && hold_ >= config_.lock_hold_periods) {
        state_ = LockState::Locked;
        set_gains(config_.locked_bandwidth);
    }
}

void DriftServo::pin() noexcept {
    integral_ = 0.0;
    ratio_ = 1.0;
    state_ = LockState::Pinned;
}

void DriftServo::release() noexcept {
    mean_error_ = 0.0;
    periods_ = 0;
    hold_ = 0;
    at_bound_ = 0;
    state_ = LockState::Locking;
    set_gains(config_.bandwidth);
}

}  // namespace sonora::clock_domain
