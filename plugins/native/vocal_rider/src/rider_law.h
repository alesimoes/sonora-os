// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rider's law (ADR-0416), one sample at a time, on the mean over channels
// of the K-weighted squares:
//
//   fast:  one-pole on the power, 10 ms; decides whether there is a voice
//          (on at Idle, off 3 dB under it).
//   level: one-pole on the power, updated only while fast is at or above
//          Idle, so a breath or a pause does not drag the reading down and
//          make the next word jump.
//   ride:  wanted = clamp(Target - level, Range down, Range up) with a voice,
//          0 dB without; a one-pole in dB, one time going down, one going up.
//
// Level is -0.691 + 10 log10(power) (BS.1770-5 eq. 2, one channel), so a
// 997 Hz sine reads 3.01 dB under its peak and Target reads like LUFS.
#pragma once

#include <cmath>

#include "sonora/rt.h"

namespace sonora::native::vocal_rider {

inline constexpr double kFastSeconds = 0.010;
inline constexpr double kIdleHysteresisDb = 3.0;
inline constexpr double kLevelFloorDb = -120.0;

struct Times {
    double level, down, up;  // seconds
};
inline constexpr Times kSlow = {0.300, 0.200, 0.800};
inline constexpr Times kFast = {0.100, 0.030, 0.150};

inline double level_db(double power) noexcept {
    if (!(power > 1e-12)) return kLevelFloorDb;
    const double db = -0.691 + 10.0 * std::log10(power);
    return db < kLevelFloorDb ? kLevelFloorDb : db;
}
inline double power_of(double db) noexcept { return std::pow(10.0, (db + 0.691) * 0.1); }
inline double one_pole(double seconds, double sample_rate) noexcept {
    return 1.0 - std::exp(-1.0 / (seconds * sample_rate));
}

class RiderLaw {
public:
    void prepare(double sample_rate) noexcept {
        rate_ = sample_rate;
        a_fast_ = one_pole(kFastSeconds, rate_);
        set_fast(false);
    }
    void set_fast(bool fast) noexcept SONORA_RT {
        const Times& t = fast ? kFast : kSlow;
        a_level_ = one_pole(t.level, rate_);
        a_down_ = one_pole(t.down, rate_);
        a_up_ = one_pole(t.up, rate_);
    }
    void reset() noexcept SONORA_RT {
        fast_ = level_power_ = ride_db_ = 0.0;
        level_db_ = kLevelFloorDb;
        active_ = primed_ = false;
    }
    // Returns the fader's position in dB.
    double tick(double power, double target, double down, double up, double idle) noexcept SONORA_RT {
        fast_ += a_fast_ * (power - fast_);
        const double fast_db = level_db(fast_);
        if (fast_db >= idle) {
            active_ = true;
            // The first word starts the reading at Target: the fader leaves
            // unity from where it is, not from a level of nothing.
            if (!primed_) {
                level_power_ = power_of(target);
                primed_ = true;
            }
            level_power_ += a_level_ * (power - level_power_);
            level_db_ = level_db(level_power_);
        } else if (fast_db < idle - kIdleHysteresisDb) {
            active_ = false;
        }
        double want = 0.0;
        if (active_) {
            want = target - level_db_;
            if (want < down) want = down;
            if (want > up) want = up;
        }
        ride_db_ += (want < ride_db_ ? a_down_ : a_up_) * (want - ride_db_);
        return ride_db_;
    }

    double ride_db() const noexcept { return ride_db_; }
    double level() const noexcept { return level_db_; }
    bool active() const noexcept { return active_; }

private:
    double rate_ = 48000.0;
    double a_fast_ = 1.0, a_level_ = 1.0, a_down_ = 1.0, a_up_ = 1.0;
    double fast_ = 0.0, level_power_ = 0.0, ride_db_ = 0.0, level_db_ = kLevelFloorDb;
    bool active_ = false, primed_ = false;
};

}  // namespace sonora::native::vocal_rider
