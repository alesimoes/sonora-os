// SPDX-License-Identifier: GPL-3.0-or-later
#include "root_guard.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::root {

namespace {
constexpr double kKeyLowHz = 200.0;
constexpr double kAttack = 0.005;
constexpr double kRelease = 0.120;
// Longer than half a period of the lowest note, so the gain rests between the
// crests of a held note instead of riding each one.
constexpr double kCrestHold = 0.020;
constexpr double kCrestFall = 0.150;
}  // namespace

void RootGuard::prepare(double fs, double limit_gain) noexcept {
    limit_ = limit_gain;
    limit_step_ = 0.0;
    low_a_ = 1.0 - std::exp(-dsp::kTwoPi * kKeyLowHz / fs);
    attack_a_ = 1.0 - dsp::time_constant_coeff(kAttack, fs);
    release_a_ = 1.0 - dsp::time_constant_coeff(kRelease, fs);
    crest_fall_ = dsp::time_constant_coeff(kCrestFall, fs);
    hold_ = static_cast<std::uint32_t>(kCrestHold * fs);
    reset();
}

void RootGuard::reset() noexcept {
    low1_ = low2_ = key_level_ = 0.0;
    duck_ = 1.0;
    duck_step_ = 0.0;
    crest_ = 0.0;
    hold_left_ = 0;
}

void RootGuard::control(double duck_db, double threshold_db, double limit_gain, std::uint32_t frames) noexcept {
    const double over = dsp::gain_to_db(key_level_) - threshold_db;
    const double target = dsp::db_to_gain(-dsp::clamp(over, 0.0, duck_db));
    duck_step_ = (target - duck_) / static_cast<double>(frames);
    limit_step_ = (limit_gain - limit_) / static_cast<double>(frames);
}

double RootGuard::limited(double a) noexcept {
    if (a >= crest_) {
        crest_ = a;
        hold_left_ = hold_;
    } else if (hold_left_ > 0) {
        --hold_left_;
    } else {
        crest_ *= crest_fall_;
        // The fall may pass under this very sample.
        if (crest_ < a) crest_ = a;
    }
    return crest_ > limit_ ? limit_ / crest_ : 1.0;
}

double RootGuard::gain(double peak, double key) noexcept {
    low1_ += low_a_ * (key - low1_);
    low2_ += low_a_ * (low1_ - low2_);
    const double k = std::fabs(low2_);
    key_level_ += (k > key_level_ ? attack_a_ : release_a_) * (k - key_level_);
    duck_ += duck_step_;
    limit_ += limit_step_;
    return duck_ * limited(peak * duck_);
}

}  // namespace sonora::native::root
