// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/clock_domain/drift_servo.h"

#include <algorithm>
#include <cmath>

namespace sonora::clock_domain {

DriftServo::DriftServo(const ServoConfig& config, uint32_t period)
    // The error moves by period x ratio error each period, so both gains are
    // per frame of period; ki = kp^2 / 4 per period is critical damping.
    : kp_(config.bandwidth / std::max<uint32_t>(period, 1)),
      ki_(config.bandwidth * config.bandwidth / 4.0 / std::max<uint32_t>(period, 1)),
      bound_(config.max_ppm * 1e-6),
      config_(config) {}

double DriftServo::update(double error) noexcept {
    if (state_ == LockState::Pinned || state_ == LockState::Gone) return ratio_;
    // Clamped integral: a follower past the bound must not wind up a ratio
    // that takes seconds to come back once it is in range again.
    integral_ = std::clamp(integral_ + ki_ * error, -bound_, bound_);
    ratio_ = 1.0 + std::clamp(kp_ * error + integral_, -bound_, bound_);
    if (state_ == LockState::Locking) {
        ++periods_;
        hold_ = std::fabs(error) <= config_.lock_tolerance ? hold_ + 1 : 0;
        if (periods_ >= config_.lock_min_periods && hold_ >= config_.lock_hold_periods) {
            state_ = LockState::Locked;
        }
    }
    return ratio_;
}

void DriftServo::pin() noexcept {
    integral_ = 0.0;
    ratio_ = 1.0;
    state_ = LockState::Pinned;
}

void DriftServo::release() noexcept {
    periods_ = 0;
    hold_ = 0;
    state_ = LockState::Locking;
}

}  // namespace sonora::clock_domain
