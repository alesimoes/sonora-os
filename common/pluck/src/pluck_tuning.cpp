// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pluck/pluck_tuning.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/pluck/pluck_string.h"

namespace sonora::pluck {

namespace {

constexpr double kPi = 3.14159265358979323846;

double omega(double hz, double rate) { return 2.0 * kPi * hz / rate; }

}  // namespace

double allpass_delay(double a, double hz, double rate) {
    const double w = omega(hz, rate);
    const std::complex<double> zi = std::polar(1.0, -w);
    const double phase = std::arg(a + zi) - std::arg(1.0 + a * zi);
    return -phase / w;
}

bool solve_tuning(double hz, double rate, LoopTuning& out) {
    if (!(hz > 0.0) || !(rate > 0.0)) return false;
    const double period = rate / hz;
    if (!(period >= 3.0)) return false;
    // The loss filter takes one sample; the all-pass the rest past m. Kept in
    // [0.5, 1.5): there the first-order Thiran all-pass is stable and flat.
    const double need = period - 1.0;
    const double m = std::floor(need - 0.5);
    const double frac = need - m;
    // The phase delay at the fundamental, not at DC, is what sets the pitch:
    // a few fixed-point steps move the design delay until it lands there.
    double d = frac;
    double a = 0.0;
    for (int i = 0; i < 6; ++i) {
        a = (1.0 - d) / (1.0 + d);
        d += frac - allpass_delay(a, hz, rate);
    }
    a = (1.0 - d) / (1.0 + d);
    out.m = static_cast<std::size_t>(m);
    out.allpass_a = a;
    out.delay = allpass_delay(a, hz, rate);
    return true;
}

double loss_magnitude(double b, double hz, double rate) {
    return std::fabs(1.0 - 2.0 * b * (1.0 - std::cos(omega(hz, rate))));
}

double solve_loss(double hz, double rate, double t60_s, double ref_t60_s) {
    const double ref = std::min(kBrightRefHz, 0.45 * rate);
    if (!(ref > hz * 1.05) || !(ref_t60_s < t60_s)) return 0.0;
    // Per loop pass the partial at f keeps g|L(f)|; a pass is one period, so
    // T60(f) = -3 / (hz log10(g|L(f)|)). The ratio of the two passes is free of g.
    const double r = std::pow(10.0, -3.0 / hz * (1.0 / ref_t60_s - 1.0 / t60_s));
    const double c0 = 1.0 - std::cos(omega(hz, rate));
    const double cr = 1.0 - std::cos(omega(ref, rate));
    const double den = 2.0 * (cr - r * c0);
    if (!(den > 1e-12)) return 0.0;
    return std::clamp((1.0 - r) / den, 0.0, 0.25);
}

double solve_gain(double hz, double rate, double b, double t60_s) {
    const double target = std::pow(10.0, -3.0 / (t60_s * hz));
    const double l = loss_magnitude(b, hz, rate);
    // Above 1 the loop would grow at DC, where the loss filter passes all.
    return std::min(target / std::max(l, 1e-9), 0.999999);
}

}  // namespace sonora::pluck
