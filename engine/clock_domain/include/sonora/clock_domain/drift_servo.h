// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drift servo (ADR-0289 §2): a PI loop that holds a follower's fill at
// its target by setting the resampler's ratio, for a follower within
// +-max_ppm of the master. The gains come from a bandwidth per master
// period, critically damped, so a step of drift settles without ringing: a
// wide one while locking, a narrow one once locked, so the frame clock's
// one-frame steps barely move the ratio and the delay holds still. Lock is counted in periods, never
// wall time: the error's mean must stay within the tolerance for lock_hold_periods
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
    double bandwidth = 0.02;
    double locked_bandwidth = 0.004;
    // The drift a follower may have and still lock.
    double max_ppm = 1000.0;
    // The ratio may go this much past max_ppm, so a follower right at the
    // edge can still bring a fill error back; the ratio's hard bound is
    // max_ppm + headroom_ppm.
    double headroom_ppm = 100.0;
    uint32_t lock_min_periods = 256;
    uint32_t lock_hold_periods = 128;
    // Frames of mean fill error under which a period counts towards lock.
    // The frame clock is whole frames, so the error itself steps by one;
    // lock reads its mean over about 32 periods.
    double lock_tolerance = 0.25;
    // A locked follower whose mean error passes this many frames, or whose
    // ratio sits at the bound for unlock_bound_periods in a row, is not
    // following the master any more: it goes back to Locking, so can_arm
    // never says Locked about a follower the servo has lost.
    double unlock_error = 4.0;
    uint32_t unlock_bound_periods = 64;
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
    // The follower's clock stalled or restarted: lock again from the ratio
    // held, the integral kept, the error's history dropped.
    void resync() noexcept SONORA_RT { release(); }
    void gone() noexcept SONORA_RT { state_ = LockState::Gone; }

private:
    void set_gains(double bandwidth) noexcept SONORA_RT;
    void track_lock(double error) noexcept SONORA_RT;

    const double period_;
    const double bound_;
    double kp_ = 0.0;
    double ki_ = 0.0;
    const ServoConfig config_;
    double integral_ = 0.0;
    double ratio_ = 1.0;
    double mean_error_ = 0.0;
    uint32_t periods_ = 0;
    uint32_t hold_ = 0;
    uint32_t at_bound_ = 0;
    LockState state_ = LockState::Locking;
};

}  // namespace sonora::clock_domain
