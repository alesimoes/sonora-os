// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/side_crossover.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::bass_mono {

namespace {

// 1 / x with 3 x^4 + 14 x^2 - 1 = 0 (side_crossover.h).
constexpr double kCleanDialRatio = 3.7697616;
constexpr double kPi = 3.14159265358979323846;
constexpr double kButterworthQ = 0.7071067811865476;
// The second section of a third-order Butterworth (s^2 + s + 1).
constexpr double kButterworth3Q = 1.0;

}  // namespace

void SideCrossover::set_freq(double hz, double sample_rate) noexcept {
    const double top = dsp::kMaxFreqRatio * sample_rate;
    const double corner = slope_ == kCrossoverCleanDial ? kCleanDialRatio * hz : hz;
    const double f = corner > top ? top : corner;
    // Prewarped at the corner, so the analog corner lands exactly.
    const double g = std::tan(kPi * f / sample_rate);
    big_g_ = g / (1.0 + g);
    if (slope_ < 2 || slope_ >= kCrossoverClean) return;
    // Bilinear, prewarped: the digital pair is the analog pair at a warped
    // frequency, so LP + HP keeps its analog all-pass identity exactly.
    const double q = slope_ == 2 ? kButterworth3Q : kButterworthQ;
    const auto design = [&](dsp::Shape sh) {
        return dsp::SvfState::derive(dsp::to_svf(dsp::design_bilinear({sh, f, q, 0.0}, sample_rate)));
    };
    lp_d_ = design(dsp::Shape::LowPass);
    hp_d_ = design(dsp::Shape::HighPass);
}

void SideCrossover::reset() noexcept {
    for (auto& p : pole_) p.s = 0.0;
    for (auto& s : lp_s_) s.reset();
    for (auto& s : hp_s_) s.reset();
}

void SideCrossover::tick(double x, double& low, double& high) noexcept {
    switch (slope_) {
    case 0: {
        low = pole_[0].lp(big_g_, x);
        high = x - low;
        break;
    }
    case 1: {
        // LR2: LP2 = a2, HP2 = (1 - LP1)^2 x = x - 2 a1 + a2; the high leg is
        // inverted, both legs go through the same first-order all-pass.
        const double a1 = pole_[0].lp(big_g_, x);
        const double a2 = pole_[1].lp(big_g_, a1);
        low = pole_[2].allpass(big_g_, a2);
        high = -pole_[3].allpass(big_g_, x - 2.0 * a1 + a2);
        break;
    }
    case 2: {
        low = pole_[0].lp(big_g_, lp_s_[0].tick(lp_d_, x));
        const double hb = hp_s_[0].tick(hp_d_, x);
        high = hb - pole_[1].lp(big_g_, hb);
        break;
    }
    case kCrossoverClean:
    case kCrossoverCleanDial: {
        // Two cascaded one-poles, high = x - low: the legs sum to exactly 1, so
        // there is no all-pass phase (ADR-0382 amendment 3).
        const double a1 = pole_[0].lp(big_g_, x);
        low = pole_[1].lp(big_g_, a1);
        high = x - low;
        break;
    }
    default: {
        low = lp_s_[1].tick(lp_d_, lp_s_[0].tick(lp_d_, x));
        high = hp_s_[1].tick(hp_d_, hp_s_[0].tick(hp_d_, x));
        break;
    }
    }
}

}  // namespace sonora::native::bass_mono
