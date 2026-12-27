// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's stereo power tracker (ADR-0383 step 1): one-pole averages of
// L^2, R^2 and L*R with the WINDOW time constant. The readings follow
// dsp::StereoImage's conventions (balance positive when the right is louder,
// correlation P_LR / sqrt(P_L P_R)), but with a time constant the user sets,
// since StereoImage's windows are fixed.
#pragma once

#include "sonora/rt.h"

namespace sonora::native::stereo_lock {

struct BandPowers {
    double l = 0.0, r = 0.0, lr = 0.0;
};

class BandTracker {
public:
    // Below this mean square (-90 dBFS) on both sides there is no reading:
    // a correction computed from rounding noise would wander.
    static constexpr double kFloor = 1e-9;

    void set_coefficient(double a) noexcept { a_ = a; }
    void reset() noexcept { p_ = BandPowers{}; }

    void tick(double l, double r) noexcept SONORA_RT {
        p_.l += a_ * (l * l - p_.l);
        p_.r += a_ * (r * r - p_.r);
        p_.lr += a_ * (l * r - p_.lr);
    }
    // Once per control block: values the flush-to-zero mode would only
    // catch one at a time decay to exact zero together, so a silent band
    // stops costing and reads as silent.
    void flush() noexcept SONORA_RT;

    bool finite() const noexcept { return p_.l - p_.l == 0.0 && p_.r - p_.r == 0.0 && p_.lr - p_.lr == 0.0; }
    const BandPowers& powers() const noexcept { return p_; }
    bool active() const noexcept { return p_.l > kFloor || p_.r > kFloor; }
    double balance_db() const noexcept SONORA_RT;
    double correlation() const noexcept SONORA_RT;
    // Side against mid, dB: 0 is as much side as mid. Bounded to +-60.
    double width_db() const noexcept SONORA_RT;

    // The one-pole coefficient for a time constant of `ms` at `rate`.
    static double coefficient(double ms, double rate) noexcept;

private:
    BandPowers p_;
    double a_ = 1.0;
};

}  // namespace sonora::native::stereo_lock
