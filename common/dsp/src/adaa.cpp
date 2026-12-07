// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tabulated curve and its first-order ADAA (adaa.h).
#include "sonora/dsp/adaa.h"

namespace sonora::dsp {

void ValveCurve::integrate() {
    // Trapezoid per cell: exact for the piecewise-linear f.
    F_[0] = 0.0;
    for (std::size_t i = 1; i < f_.size(); ++i) F_[i] = F_[i - 1] + 0.5 * h_ * (f_[i - 1] + f_[i]);
}

double ValveCurve::eval(double x) const noexcept SONORA_RT {
    const std::size_t n = f_.size();
    if (n < 2 || !(x == x)) return 0.0;
    if (x <= lo_) return f_[0];
    if (x >= hi_) return f_[n - 1];
    const double u = (x - lo_) * inv_h_;
    std::size_t i = static_cast<std::size_t>(u);
    if (i >= n - 1) i = n - 2;
    const double t = u - static_cast<double>(i);
    return f_[i] + t * (f_[i + 1] - f_[i]);
}

double ValveCurve::antiderivative(double x) const noexcept SONORA_RT {
    const std::size_t n = f_.size();
    if (n < 2 || !(x == x)) return 0.0;
    if (x <= lo_) return f_[0] * (x - lo_);
    if (x >= hi_) return F_[n - 1] + f_[n - 1] * (x - hi_);
    const double u = (x - lo_) * inv_h_;
    std::size_t i = static_cast<std::size_t>(u);
    if (i >= n - 1) i = n - 2;
    const double t = u - static_cast<double>(i);
    // Integral over [x_i, x_i + t h] of f_i + s (f_{i+1} - f_i) / h.
    return F_[i] + h_ * t * (f_[i] + 0.5 * t * (f_[i + 1] - f_[i]));
}

double ValveCurve::slope(double x) const noexcept SONORA_RT {
    return (eval(x + 0.5 * h_) - eval(x - 0.5 * h_)) * inv_h_;
}

double ValveCurve::process(double x) noexcept SONORA_RT {
    if (!std::isfinite(x)) x = 0.0;
    const double Fx = antiderivative(x);
    const double dx = x - x1_;
    double y;
    if (std::fabs(dx) < kMinStep) {
        y = eval(0.5 * (x + x1_));
    } else {
        y = (Fx - F1_) / dx;
    }
    x1_ = x;
    F1_ = Fx;
    return y;
}

}  // namespace sonora::dsp
