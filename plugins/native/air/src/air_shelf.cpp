// SPDX-License-Identifier: GPL-3.0-or-later
#include "air_shelf.h"

#include <cmath>
#include <utility>

#include "sonora/dsp/math.h"

namespace sonora::native::air {

namespace {

constexpr double kMatchedBelow = 0.2;  // of the sample rate
constexpr double kFitTop = 0.47;       // of the sample rate
constexpr int kLowPoints = 16;         // log spaced, 20 Hz to under 1 kHz
constexpr int kIterations = 6;
// Under this boost the fit's equations become singular; the filter is
// designed here and its distance from unity scaled down.
constexpr double kFitFloorDb = 0.5;
// A second-order fit with a smaller leading term has a pole next to -1.
constexpr double kMinB2 = 1e-6;
constexpr double kMinA2 = 1e-4;

// |H(j x)|^2 of the cookbook high shelf, x = f / f0.
double target(double x, double q, double a) noexcept {
    const double damp = std::sqrt(a) / q * x;
    const double nr = a - a * a * x * x, ni = a * damp;
    const double dr = a - x * x;
    return (nr * nr + ni * ni) / (dr * dr + damp * damp);
}

struct Fit {
    double b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

bool solve(double (&m)[4][5], int n, double (&x)[4]) noexcept {
    for (int c = 0; c < n; ++c) {
        int piv = c;
        for (int r = c + 1; r < n; ++r)
            if (std::fabs(m[r][c]) > std::fabs(m[piv][c])) piv = r;
        if (!(std::fabs(m[piv][c]) > 0.0)) return false;
        for (int k = 0; k <= n; ++k) std::swap(m[c][k], m[piv][k]);
        for (int r = c + 1; r < n; ++r) {
            const double f = m[r][c] / m[c][c];
            for (int k = c; k <= n; ++k) m[r][k] -= f * m[c][k];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double acc = m[r][n];
        for (int k = r + 1; k < n; ++k) acc -= m[r][k] * x[k];
        x[r] = acc / m[r][r];
    }
    return true;
}

// Least squares of b(t) - T a(t) = T - 1, weighted to a relative error.
bool fit(const std::array<double, ShelfDesigner::kPoints>& t, const std::array<double, ShelfDesigner::kPoints>& tt,
         bool second, Fit& out) noexcept {
    const int n = second ? 4 : 2;
    std::array<double, ShelfDesigner::kPoints> den;
    den.fill(1.0);
    for (int it = 0; it < kIterations; ++it) {
        double m[4][5] = {};
        for (int p = 0; p < ShelfDesigner::kPoints; ++p) {
            const double u = t[p], T = tt[p];
            // The unknowns' columns, then the right-hand side.
            double row[5] = {u, u * u, -T * u, -T * u * u, T - 1.0};
            if (!second) {
                row[1] = -T * u;
                row[2] = T - 1.0;
            }
            const double w = 1.0 / (T * den[p] * T * den[p]);
            for (int i = 0; i < n; ++i)
                for (int k = 0; k <= n; ++k) m[i][k] += w * row[i] * row[k];
        }
        double x[4] = {};
        if (!solve(m, n, x)) return false;
        out = second ? Fit{x[0], x[1], x[2], x[3]} : Fit{x[0], 0.0, x[1], 0.0};
        for (int p = 0; p < ShelfDesigner::kPoints; ++p)
            den[p] = std::fabs(1.0 + out.a1 * t[p] + out.a2 * t[p] * t[p]);
    }
    return true;
}

bool realisable(const Fit& f) noexcept {
    if (!(f.b2 > kMinB2 && f.a2 > kMinA2)) return false;
    return f.b1 + 2.0 * std::sqrt(f.b2) > 0.0 && f.a1 + 2.0 * std::sqrt(f.a2) > 0.0;
}

// The minimum-phase half of 1 + x1 t + x2 t^2 is c(s) = 1 + c1 s + c2 s^2 at
// s = (z - 1)/(z + 1).
struct Half {
    double z0, z1, z2;  // coefficients of 1, z^-1, z^-2
};
Half factor(double x1, double x2) noexcept {
    if (x2 > 0.0) {
        const double c2 = std::sqrt(x2);
        const double c1 = std::sqrt(x1 + 2.0 * c2);
        return {1.0 + c1 + c2, 2.0 - 2.0 * c2, 1.0 - c1 + c2};
    }
    const double c1 = std::sqrt(x1);
    return {1.0 + c1, 1.0 - c1, 0.0};
}

dsp::BiquadCoeffs to_biquad(const Fit& f) noexcept {
    const Half num = factor(f.b1, f.b2);
    const Half den = factor(f.a1, f.a2);
    dsp::BiquadCoeffs c;
    c.b0 = num.z0 / den.z0;
    c.b1 = num.z1 / den.z0;
    c.b2 = num.z2 / den.z0;
    c.a1 = den.z1 / den.z0;
    c.a2 = den.z2 / den.z0;
    return c;
}

}  // namespace

void ShelfDesigner::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    const double top = kFitTop * sample_rate;
    for (int i = 0; i < kPoints; ++i) {
        hz_[i] = i < kLowPoints ? 20.0 * std::pow(50.0, static_cast<double>(i) / kLowPoints)
                                : 1000.0 + (top - 1000.0) * static_cast<double>(i - kLowPoints + 1) /
                                               (kPoints - kLowPoints);
        const double v = std::tan(dsp::kPi * hz_[i] / sample_rate);
        t_[i] = v * v;
    }
}

dsp::BiquadCoeffs ShelfDesigner::design(double freq_hz, double q, double gain_db) const noexcept {
    if (gain_db == 0.0) return {};
    const dsp::FilterSpec spec{dsp::Shape::HighShelf, freq_hz, q, gain_db};
    if (freq_hz <= kMatchedBelow * rate_ || gain_db < 0.0) return dsp::design_matched(spec, rate_);

    const double fit_db = gain_db < kFitFloorDb ? kFitFloorDb : gain_db;
    const double a = std::pow(10.0, fit_db / 40.0);
    std::array<double, kPoints> tt;
    for (int i = 0; i < kPoints; ++i) tt[i] = target(hz_[i] / freq_hz, q, a);

    Fit f;
    if (!(fit(t_, tt, true, f) && realisable(f))) {
        if (!(fit(t_, tt, false, f) && f.b1 > 0.0 && f.a1 > 0.0)) return dsp::design_matched(spec, rate_);
    }
    dsp::BiquadCoeffs c = to_biquad(f);
    if (gain_db < kFitFloorDb) {
        // H = 1 + k (H_floor - 1): same poles, so as stable as the fit.
        const double k = (dsp::db_to_gain(gain_db) - 1.0) / (dsp::db_to_gain(kFitFloorDb) - 1.0);
        c.b0 = 1.0 + k * (c.b0 - 1.0);
        c.b1 = c.a1 + k * (c.b1 - c.a1);
        c.b2 = c.a2 + k * (c.b2 - c.a2);
    }
    return c;
}

}  // namespace sonora::native::air
