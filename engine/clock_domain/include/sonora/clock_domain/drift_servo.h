// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drift servo (ADR-0289 §2): a PI loop that holds a follower's fill at
// its target by setting the resampler's ratio, bounded to +-max_ppm. The
// gains come from one bandwidth, per master period, critically damped, so a
// step of drift settles without ringing. Lock is counted in periods, never
// wall time: the error must stay within the tolerance for lock_hold_periods
// in a row, after at least lock_min_periods.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::clock_domain {

// Published as a number to the control thread; append only.
enum class LockState : uint32_t {
    Locking = 0,
    Locked = 1,
    // Both devices on the same clock (ADR-0125): ratio 1, a fixed delay.
    Pinned = 2,
    // The follower is gone (ADR-0007 DeviceGone, per device).
    Gone = 3,
};

struct ServoConfig {
    // Loop bandwidth: the fraction of the error the proportional term takes
    // out per period. Time constant about 1 / bandwidth periods.
    double bandwidth = 0.01;
    double max_ppm = 1000.0;
    uint32_t lock_min_periods = 256;
    uint32_t lock_hold_periods = 128;
    // Frames of fill error under which a period counts towards lock.
    double lock_tolerance = 1.0;
};

class DriftServo {
public:
    DriftServo(const ServoConfig& config, uint32_t period);

    // One master period with the fill error (frames above target); returns
    // the ratio to resample at.
    double update(double error) noexcept SONORA_RT;
    LockState state() const noexcept { return state_; }
    double ratio() const noexcept { return ratio_; }
    void pin() noexcept SONORA_RT;
    // The shared clock is gone: lock again from the ratio held.
    void release() noexcept SONORA_RT;
    void gone() noexcept SONORA_RT { state_ = LockState::Gone; }

private:
    const double kp_;
    const double ki_;
    const double bound_;
    const ServoConfig config_;
    double integral_ = 0.0;
    double ratio_ = 1.0;
    uint32_t periods_ = 0;
    uint32_t hold_ = 0;
    LockState state_ = LockState::Locking;
};

}  // namespace sonora::clock_domain
