// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Clip's transfer curve, its residual and the residual's antiderivative,
// shared by process() and (independently re-derived) by the suite.
//
// Knee: for k < |x| < xe = 2c - k the slope falls linearly from 1 to 0,
//   f = k + t - t^2 / (2W), t = |x| - k, W = xe - k = 2 (c - k),
// so f(xe) = k + W/2 = c with zero slope: C1 at both joins. W = 0 is the
// hard clip. f is odd; r = f - x is odd, its antiderivative R is even.
#pragma once

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/native/clip.h"

namespace sonora::native::clip_curve {

struct Knee {
    double k = 1.0;   // knee start (linear)
    double c = 1.0;   // ceiling (linear)
    double w = 0.0;   // knee width in input units, 2 (c - k)
    double xe = 1.0;  // where the curve reaches the ceiling
};

// softness_pct in 0..100.
inline Knee make_knee(double ceiling_db, double softness_pct) noexcept {
    Knee n;
    n.c = dsp::db_to_gain(ceiling_db);
    n.k = n.c * dsp::db_to_gain(-clip::kKneeDepthDb * 0.01 * softness_pct);
    n.w = 2.0 * (n.c - n.k);
    n.xe = n.k + n.w;
    return n;
}

inline double curve(const Knee& n, double x) noexcept {
    const double a = std::fabs(x);
    if (a <= n.k) return x;
    double v = n.c;
    if (a < n.xe) {
        const double t = a - n.k;
        v = n.k + t - t * t / (2.0 * n.w);
    }
    return std::copysign(v, x);
}

// |r| side, a >= 0; r(x) = sign(x) * residual_abs(|x|).
inline double residual_abs(const Knee& n, double a) noexcept {
    if (a <= n.k) return 0.0;
    if (a < n.xe) {
        const double t = a - n.k;
        return -t * t / (2.0 * n.w);
    }
    return n.c - a;
}

inline double residual(const Knee& n, double x) noexcept {
    return std::copysign(residual_abs(n, std::fabs(x)), x);
}

// R(x) = integral of r from 0, even in x.
inline double residual_integral(const Knee& n, double x) noexcept {
    const double a = std::fabs(x);
    if (a <= n.k) return 0.0;
    if (a < n.xe) {
        const double t = a - n.k;
        return -t * t * t / (6.0 * n.w);
    }
    return -n.w * n.w / 6.0 + n.c * (a - n.xe) - 0.5 * (a * a - n.xe * n.xe);
}

// First-order ADAA of the residual (Parker et al. DAFx-16; Bilbao et al.
// IEEE SPL 2017, eq. 8): (R(x) - R(x1)) / (x - x1), the residual at the
// midpoint when the step is too small for the quotient. The step threshold
// is relative: at +120 dBFS R is ~1e12 and the quotient would otherwise
// amplify double rounding.
struct ResidualAdaa {
    double x1 = 0.0;
    void reset() noexcept { x1 = 0.0; }
    double tick(const Knee& n, double x) noexcept {
        const double d = x - x1;
        const double scale = 1.0 + std::fmax(std::fabs(x), std::fabs(x1));
        double r;
        if (std::fabs(d) < 1e-6 * scale) {
            r = residual(n, 0.5 * (x + x1));
        } else {
            r = (residual_integral(n, x) - residual_integral(n, x1)) / d;
        }
        x1 = x;
        return r;
    }
};

}  // namespace sonora::native::clip_curve
