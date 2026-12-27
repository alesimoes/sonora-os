// SPDX-License-Identifier: GPL-3.0-or-later
//
// The second and third harmonic of the 40-100 Hz band, so that the weight is
// heard on a speaker that does not play it (Larsen and Aarts, "Audio Bandwidth
// Extension", 2004, on the missing fundamental).
//
// The band is divided by its own envelope and put through the Chebyshev
// polynomials T2 and T3, which turn a full-scale cosine into exactly its second
// and third harmonic (Arfib, JAES 27(10), 1979): the harmonics follow the level
// instead of growing with its square and cube. A polynomial of third order
// triples the band and no more, and the band ends near 100 Hz, so nothing comes
// near Nyquist: no oversampling, and the test measures what is left.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

class LowHarmonics {
public:
    void prepare(double sample_rate) noexcept {
        dsp::FilterSpec s[5];
        dsp::butterworth_sections(4, false, 100.0, s);
        in_[0] = dsp::design_matched(s[0], sample_rate);
        in_[1] = dsp::design_matched(s[1], sample_rate);
        in_[2] = dsp::design_matched({dsp::Shape::HighPass, 40.0, 0.7071067811865476, 0.0}, sample_rate);
        dsp::butterworth_sections(4, true, 80.0, s);
        out_[0] = dsp::design_matched(s[0], sample_rate);
        out_[1] = dsp::design_matched(s[1], sample_rate);
        out_[2] = dsp::design_matched({dsp::Shape::LowPass, 300.0, 0.7071067811865476, 0.0}, sample_rate);
        release_ = dsp::time_constant_coeff(0.050, sample_rate);
        reset();
    }
    void reset() noexcept SONORA_RT {
        for (auto& s : in_s_) s.reset();
        for (auto& s : out_s_) s.reset();
        envelope_ = 0.0;
    }
    double process(double mid) noexcept SONORA_RT {
        double x = mid;
        for (int k = 0; k < 3; ++k) x = in_s_[k].tick(in_[k], x);
        // Never under the sample itself, so |u| <= 1, where the polynomials are
        // bounded by 1.
        envelope_ = std::fmax(std::fabs(x), envelope_ * release_);
        double y = 0.0;
        if (envelope_ > 1e-6) {
            const double u = x / envelope_;
            const double t2 = 2.0 * u * u - 1.0;
            const double t3 = u * (4.0 * u * u - 3.0);
            y = envelope_ * (kSecond * t2 + kThird * t3);
        }
        for (int k = 0; k < 3; ++k) y = out_s_[k].tick(out_[k], y);
        return y;
    }

private:
    static constexpr double kSecond = 0.7, kThird = 0.5;
    dsp::BiquadCoeffs in_[3], out_[3];
    dsp::BiquadState in_s_[3], out_s_[3];
    double envelope_ = 0.0, release_ = 0.0;
};

}  // namespace sonora::native::mastering2
