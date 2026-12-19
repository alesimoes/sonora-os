// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_tracker.h"

#include <cmath>

namespace sonora::native::stereo_lock {

namespace {
// Far below kFloor: anything here is a tail, not a signal.
constexpr double kTiny = 1e-30;
}  // namespace

void BandTracker::flush() noexcept {
    if (std::fabs(p_.l) < kTiny) p_.l = 0.0;
    if (std::fabs(p_.r) < kTiny) p_.r = 0.0;
    if (std::fabs(p_.lr) < kTiny) p_.lr = 0.0;
}

double BandTracker::balance_db() const noexcept {
    // A side under the floor reads as the floor, so one-sided material
    // gives a large, finite imbalance rather than +-inf.
    const double l = p_.l > kFloor ? p_.l : kFloor;
    const double r = p_.r > kFloor ? p_.r : kFloor;
    return 10.0 * std::log10(r / l);
}

double BandTracker::correlation() const noexcept {
    const double den = std::sqrt(p_.l * p_.r);
    if (!(den > kFloor * 1e-3)) return 0.0;  // also NaN
    const double rho = p_.lr / den;
    return rho > 1.0 ? 1.0 : (rho < -1.0 ? -1.0 : rho);
}

double BandTracker::coefficient(double ms, double rate) noexcept {
    const double tau = ms * 1e-3 * rate;
    return tau < 1.0 ? 1.0 : 1.0 - std::exp(-1.0 / tau);
}

}  // namespace sonora::native::stereo_lock
