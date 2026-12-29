// SPDX-License-Identifier: GPL-3.0-or-later
//
// ValveCurve: a static (memoryless) transfer curve, tabulated once in
// prepare, played back with first-order antiderivative anti-aliasing
// (ADR-0357). The cheap path for eco modes and for stages whose reactive
// parts are modelled elsewhere (the vari-mu pair, plan plugins.valve_drive).
//
// First-order ADAA, after
// - J. D. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of
//   nonlinear waveshaping using continuous-time convolution", DAFx-16,
//   Brno, 2016, equation (11), and
// - S. Bilbao, F. Esqueda, J. D. Parker, V. Välimäki, "Antiderivative
//   antialiasing for memoryless nonlinearities", IEEE Signal Processing
//   Letters 24(7), 2017, equation (8):
//     y[n] = (F(x[n]) - F(x[n-1])) / (x[n] - x[n-1])
//   with F the antiderivative of the curve f, and f at the midpoint when
//   the step is too small for the quotient to be accurate (the
//   ill-conditioned case both papers treat the same way).
// The output is the curve convolved with a one-sample rectangle: it
// attenuates the aliases that fold back by about 12 dB per octave below
// fs/2 more than naive evaluation does, and delays the signal by half a
// sample with a gentle high-frequency droop (sinc at 0.5 sample). Run at
// 2x or more that droop sits above 20 kHz.
//
// The table: f sampled on a uniform grid over [lo, hi], linear between
// nodes, held at its end values outside (a valve saturates and cuts off,
// so the end values are the right extrapolation). F is the exact integral
// of that piecewise-linear f: quadratic in each cell, linear outside, so
// F and f agree exactly and the quotient never sees a table mismatch.
// Built in double; the quotient's cancellation is why everything here is
// double while the host's buffers are float.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::dsp {

class ValveCurve {
public:
    // Below this step (in the curve's input units) the quotient loses
    // more digits than the midpoint rule's error: Parker et al. §3.
    static constexpr double kMinStep = 1e-7;

    // Not real-time: allocates and samples f at `points` nodes over
    // [lo, hi]. f is any callable double(double), called only here.
    // False for an empty range, fewer than 2 points or a non-finite value.
    template <class F>
    bool build(F&& f, double lo, double hi, std::uint32_t points) {
        if (!(hi > lo) || points < 2) return false;
        f_.assign(points, 0.0);
        F_.assign(points, 0.0);
        lo_ = lo;
        hi_ = hi;
        h_ = (hi - lo) / static_cast<double>(points - 1);
        inv_h_ = 1.0 / h_;
        for (std::uint32_t i = 0; i < points; ++i) {
            f_[i] = f(lo + h_ * static_cast<double>(i));
            if (!std::isfinite(f_[i])) return false;
        }
        integrate();
        reset();
        return true;
    }

    bool built() const noexcept { return f_.size() >= 2; }
    double lo() const noexcept { return lo_; }
    double hi() const noexcept { return hi_; }

    // The curve itself, linear between nodes.
    double eval(double x) const noexcept SONORA_RT;
    // Its exact antiderivative, F(lo) = 0.
    double antiderivative(double x) const noexcept SONORA_RT;
    // The slope at x (central difference over one cell): small-signal gain.
    double slope(double x) const noexcept SONORA_RT;

    // Back to rest, as if the input had always been `x`.
    void reset(double x = 0.0) noexcept SONORA_RT {
        x1_ = x;
        F1_ = antiderivative(x);
    }
    // Takes up where `from`, a curve of the same tables, is.
    void copy_state(const ValveCurve& from) noexcept SONORA_RT {
        x1_ = from.x1_;
        F1_ = from.F1_;
    }
    // One sample through the anti-aliased curve.
    double process(double x) noexcept SONORA_RT;

private:
    void integrate();

    std::vector<double> f_;
    std::vector<double> F_;
    double lo_ = 0.0, hi_ = 0.0, h_ = 1.0, inv_h_ = 1.0;
    double x1_ = 0.0, F1_ = 0.0;
};

}  // namespace sonora::dsp
