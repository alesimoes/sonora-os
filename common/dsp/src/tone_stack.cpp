// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tone stack (tone_stack.h, ADR-0392).
#include "sonora/dsp/tone_stack.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::dsp {

std::complex<double> tone_stack_response(const ToneStackCircuit& c, double treble, double bass, double mid,
                                         double f_hz) noexcept {
    const double t = treble, l = bass, m = mid;
    const double R1 = c.r_treble, R2 = c.r_bass, R3 = c.r_mid, R4 = c.r_slope;
    const double C1 = c.c_treble, C2 = c.c_bass, C3 = c.c_mid;
    const double C123 = C1 * C2 * C3;
    // Yeh and Smith, DAFx-06, section 2: the coefficients of
    // H(s) = (b1 s + b2 s^2 + b3 s^3) / (1 + a1 s + a2 s^2 + a3 s^3).
    const double b1 = t * C1 * R1 + m * C3 * R3 + l * (C1 * R2 + C2 * R2) + (C1 * R3 + C2 * R3);
    const double b2 = t * (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
                      m * (C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
                      l * (C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4) +
                      l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3) +
                      (C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4);
    const double b3 = C123 * (l * m * (R1 * R2 * R3 + R2 * R3 * R4) - m * m * (R1 * R3 * R3 + R3 * R3 * R4) +
                              m * (R1 * R3 * R3 + R3 * R3 * R4) + t * R1 * R3 * R4 - t * m * R1 * R3 * R4 +
                              t * l * R1 * R2 * R4);
    const double a1 = (C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4) + m * C3 * R3 + l * (C1 * R2 + C2 * R2);
    const double a2 = m * (C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
                      l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3) -
                      m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) +
                      l * (C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4) +
                      (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 +
                       C1 * C3 * R3 * R4 + C2 * C3 * R3 * R4);
    const double a3 = C123 * (l * m * (R1 * R2 * R3 + R2 * R3 * R4) - m * m * (R1 * R3 * R3 + R3 * R3 * R4) +
                              m * (R3 * R3 * R4 + R1 * R3 * R3 - R1 * R3 * R4) + l * R1 * R2 * R4 + R1 * R3 * R4);
    const std::complex<double> s(0.0, kTwoPi * f_hz);
    return s * (b1 + s * (b2 + s * b3)) / (1.0 + s * (a1 + s * (a2 + s * a3)));
}

double tone_stack_log_taper(double rotation) noexcept SONORA_RT {
    const double x = clamp(rotation, 0.0, 1.0);
    return (std::exp(x * std::log(100.0)) - 1.0) / 99.0;
}

void ToneStack::prepare(double sample_rate, const ToneStackCircuit& circuit) noexcept {
    c_ = circuit;
    g_[0] = 2.0 * c_.c_treble * sample_rate;
    g_[1] = 2.0 * c_.c_bass * sample_rate;
    g_[2] = 2.0 * c_.c_mid * sample_rate;
    reset();
}

void ToneStack::set(double treble, double bass, double mid) noexcept SONORA_RT {
    const double t = clamp(treble, 0.0, 1.0), l = clamp(bass, 0.0, 1.0), m = clamp(mid, 0.0, 1.0);
    lower_ = m * c_.r_mid;
    upper_ = l * c_.r_bass + (1.0 - m) * c_.r_mid;
    wiper_ = t * c_.r_treble;
    const double both = lower_ + upper_;
    const double r[3][3] = {
        {c_.r_treble + both, both, lower_},
        {both, c_.r_slope + both, c_.r_slope + lower_},
        {lower_, c_.r_slope + lower_, c_.r_slope + lower_},
    };
    // v = u - R (G v - s), so (I + R G) v = u + R s. R is positive
    // semi-definite and G positive: the determinant is at least 1.
    double a[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) a[i][j] = (i == j ? 1.0 : 0.0) + r[i][j] * g_[j];
    double inv[3][3];
    inv[0][0] = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    inv[0][1] = a[0][2] * a[2][1] - a[0][1] * a[2][2];
    inv[0][2] = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    inv[1][0] = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    inv[1][1] = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    inv[1][2] = a[0][2] * a[1][0] - a[0][0] * a[1][2];
    inv[2][0] = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    inv[2][1] = a[0][1] * a[2][0] - a[0][0] * a[2][1];
    inv[2][2] = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    const double det = a[0][0] * inv[0][0] + a[0][1] * inv[1][0] + a[0][2] * inv[2][0];
    const double scale = 1.0 / det;
    for (int i = 0; i < 3; ++i) {
        n_[i] = scale * (inv[i][0] + inv[i][1] + inv[i][2]);
        for (int j = 0; j < 3; ++j) {
            k_[i][j] = scale * (inv[i][0] * r[0][j] + inv[i][1] * r[1][j] + inv[i][2] * r[2][j]);
        }
    }
}

}  // namespace sonora::dsp
