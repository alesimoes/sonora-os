// SPDX-License-Identifier: GPL-3.0-or-later
#include "kick.h"

#include <cmath>

namespace sonora::native {

namespace {
constexpr double kTwoPi = 6.283185307179586;
constexpr double kThreshold = 0.01;  // -40 dBFS: bleed under it never fires
constexpr double kOnsetRatio = 2.0;
constexpr double kRearmRatio = 1.25;
constexpr double kFastRelease = 0.020, kSlowTau = 0.060, kLevelTau = 0.002;
constexpr double kPeakWindow = 0.020, kHoldoff = 0.060, kRetriggerFade = 0.005;
constexpr double kEnd = 1e-3;                  // -60 dB: the voice is over
constexpr double kLn1000 = 6.907755278982137;  // -60 dB as a natural log
}  // namespace

void KickSub::prepare(double sample_rate) noexcept {
    fs_ = sample_rate;
    fast_k_ = std::exp(-1.0 / (kFastRelease * fs_));
    slow_a_ = 1.0 - std::exp(-1.0 / (kSlowTau * fs_));
    level_a_ = 1.0 - std::exp(-1.0 / (kLevelTau * fs_));
    fade_step_ = 1.0 / (kRetriggerFade * fs_);
    window_ = static_cast<unsigned>(kPeakWindow * fs_);
    holdoff_ = static_cast<unsigned>(kHoldoff * fs_);
    decay_s_ = -1.0;
    reset();
}

void KickSub::reset() noexcept {
    fast_ = slow_ = fade_ = 0.0;
    since_ = holdoff_;
    armed_ = true;
    triggered_ = false;
    cur_ = Voice{};
    old_ = Voice{};
}

void KickSub::set(double freq_hz, double decay_s) noexcept {
    inc_ = freq_hz / fs_;
    if (decay_s != decay_s_) {
        decay_s_ = decay_s;
        decay_k_ = std::exp(-kLn1000 / (decay_s * fs_));
    }
}

double KickSub::run(Voice& v) noexcept {
    if (v.env <= 0.0) return 0.0;
    v.level += level_a_ * (v.peak - v.level);
    const double y = std::sin(kTwoPi * v.phase) * v.level * v.env;
    v.phase += inc_;
    v.phase -= std::floor(v.phase);
    v.env *= decay_k_;
    if (v.env < kEnd) v.env = 0.0;
    ++v.age;
    return y;
}

double KickSub::tick(double band) noexcept {
    const double a = std::fabs(band);
    fast_ = a > fast_ * fast_k_ ? a : fast_ * fast_k_;
    if (fast_ < 1e-20) fast_ = 0.0;
    triggered_ = false;
    if (since_ < holdoff_) ++since_;
    if (armed_ && since_ >= holdoff_ && fast_ > kThreshold && fast_ > kOnsetRatio * slow_) {
        old_ = cur_;
        fade_ = old_.env > 0.0 ? 1.0 : 0.0;
        cur_ = Voice{};
        cur_.env = 1.0;
        armed_ = false;
        since_ = 0;
        triggered_ = true;
    } else if (fast_ < kRearmRatio * slow_) {
        armed_ = true;
    }
    slow_ += slow_a_ * (fast_ - slow_);
    if (slow_ < 1e-20) slow_ = 0.0;
    if (cur_.env > 0.0 && cur_.age < window_ && a > cur_.peak) cur_.peak = a;
    double y = run(cur_);
    if (fade_ > 0.0) {
        y += run(old_) * fade_;
        fade_ -= fade_step_;
        if (fade_ < 0.0) fade_ = 0.0;
    }
    return y;
}

}  // namespace sonora::native
