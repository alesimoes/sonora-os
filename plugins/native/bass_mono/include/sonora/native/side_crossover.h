// SPDX-License-Identifier: GPL-3.0-or-later
//
// The side signal's crossover (ADR-0382 section 2): one input, two legs, and
// the widths scale one each. Legs that are in phase (or in exact quadrature)
// add without a notch whatever the two widths are, and every sum is a flat
// all-pass, so equal widths are transparent in magnitude. Per slope:
//   6 dB/oct   first-order pair, LP + HP = 1; legs 90 degrees apart, so
//              |S'|^2 = (wL^2 + wH^2 t^2) / (1 + t^2): monotonic, no ripple.
//   12         Linkwitz-Riley second order (S. H. Linkwitz, "Active crossover
//              networks for noncoincident drivers", JAES 24(1), 1976). Its
//              legs are in phase only with the high leg inverted, which also
//              turns the side over above the corner; a first-order all-pass
//              at the same corner on both legs puts the sum's high end back
//              to +1 (sum = a second-order all-pass).
//   18         third-order Butterworth: legs in quadrature, LP + HP has
//              magnitude 1 and +1 at both ends, no inversion, no bump.
//   24         Linkwitz-Riley fourth order: legs in phase, sum all-pass.
//   4 (Clean) low = (one-pole at the corner)^2, high = x - low: the legs sum
//              to exactly 1, so the side keeps the mid's phase (1.3 deg at
//              4 corners, analytic) at the price of a 6 dB/oct fold, -4.3 dB
//              at corner/3 (ADR-0382 amendment 3). Slopes 0-3 are unchanged.
//   5 (Clean, on the dial) the same with the pole at 3.769 x the corner, where
//              the side with wL = 0 is -6 dB at the corner itself: |1 - LP^2|^2
//              = (x^4 + 4 x^2) / (1 + x^2)^2 = 1/4 at 3 x^4 + 14 x^2 - 1 = 0,
//              x = 0.26527 (ADR-0388). Slopes 0-4 are unchanged.
// The 12 and 24 legs are -6 dB at the set frequency, the 6 and 18 legs -3 dB.
// Topology-preserving one-poles (V. Zavalishin, "The Art of VA Filter
// Design", 2012) and the SVF the imager uses, so coefficients can move per
// control block without clicks. Fixed-size, no allocation.
// Public so the Finisher reuses the same kernel (plan finisher.role_rack.11h).
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"

namespace sonora::native::bass_mono {

constexpr std::uint32_t kCrossoverClean = 4;
constexpr std::uint32_t kCrossoverCleanDial = 5;

class SideCrossover {
public:
    void set_slope(std::uint32_t slope) noexcept { slope_ = slope; }
    std::uint32_t slope() const noexcept { return slope_; }
    // Recomputes the coefficients of the active slope; hz is clamped below Nyquist.
    void set_freq(double hz, double sample_rate) noexcept;
    void reset() noexcept;
    // Splits x into the legs the two widths scale.
    void tick(double x, double& low, double& high) noexcept;

private:
    struct OnePole {
        double s = 0.0;
        // The low-pass output; the high-pass is x minus it.
        double lp(double big_g, double x) noexcept {
            const double v = (x - s) * big_g;
            const double y = v + s;
            s = y + v;
            return y;
        }
        // First-order all-pass (wc - s) / (wc + s) = 2 LP - x.
        double allpass(double big_g, double x) noexcept { return 2.0 * lp(big_g, x) - x; }
    };

    std::uint32_t slope_ = 1;
    double big_g_ = 0.0;  // g / (1 + g) of the one-poles
    OnePole pole_[4];
    dsp::SvfState::Derived lp_d_, hp_d_;
    dsp::SvfState lp_s_[2], hp_s_[2];
};

}  // namespace sonora::native::bass_mono
