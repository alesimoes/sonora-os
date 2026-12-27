// SPDX-License-Identifier: GPL-3.0-or-later
#include "narrow_law.h"

#include <cmath>

namespace sonora::native::stereo_lock {

namespace {
constexpr double kSettledDb = 0.05;
constexpr double kHoldDb = 0.25;
constexpr double kSnapDb = 1e-4;
// A side that must vanish asks for -inf dB: bounded well past every range.
constexpr double kLeastGain = 1e-6;
}  // namespace

double wide_deadband(double d, double threshold) noexcept {
    if (!(threshold > 0.0)) return d;
    const double a = std::fabs(d);
    double u = (a - threshold) / (3.0 * threshold);
    if (!(u > 0.0)) return 0.0;
    if (u > 1.0) u = 1.0;
    const double y = a * u * u * (3.0 - 2.0 * u);
    return d < 0.0 ? -y : y;
}

double clamp_db(double v, double limit) noexcept {
    const double m = limit > 0.0 ? limit : 0.0;
    if (v > m) return m;
    if (v < -m) return -m;
    return v == v ? v : 0.0;
}

double narrowing_db(double k_need, double depth, double range_db) noexcept {
    if (!(k_need < 1.0) || !(depth > 0.0) || !(range_db > 0.0)) return 0.0;
    const double db = depth * 20.0 * std::log10(k_need > kLeastGain ? k_need : kLeastGain);
    return db < -range_db ? -range_db : db;
}

double hold_settled(double held, double wanted, double current) noexcept {
    if (wanted == 0.0) return 0.0;
    const bool settled = std::fabs(current - held) < kSettledDb;
    return settled && std::fabs(wanted - held) < kHoldDb ? held : wanted;
}

double glide(double current, double target, const Ballistics& b) noexcept {
    const bool grows = std::fabs(target) > std::fabs(current) && std::fabs(target - current) > kSettledDb;
    const double next = current + (grows ? b.attack : b.release) * (target - current);
    return target == 0.0 && std::fabs(next) < kSnapDb ? 0.0 : next;
}

}  // namespace sonora::native::stereo_lock
