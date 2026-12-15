// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_filters.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kPi = 3.14159265358979323846;

Biquad normalise(double b0, double b1, double b2, double a0, double a1, double a2) {
    Biquad q;
    q.b0 = b0 / a0;
    q.b1 = b1 / a0;
    q.b2 = b2 / a0;
    q.a1 = a1 / a0;
    q.a2 = a2 / a0;
    return q;
}

// A corner past 0.45 of the rate is pulled under it: the cookbook's forms
// fold over at Nyquist.
double w0(double hz, double rate) { return 2.0 * kPi * std::min(hz, 0.45 * rate) / rate; }

}  // namespace

Biquad lowpass(double hz, double q, double rate) {
    const double w = w0(hz, rate), c = std::cos(w), alpha = std::sin(w) / (2.0 * q);
    return normalise((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

Biquad highpass(double hz, double q, double rate) {
    const double w = w0(hz, rate), c = std::cos(w), alpha = std::sin(w) / (2.0 * q);
    return normalise((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
}

Biquad peaking(double hz, double q, double db, double rate) {
    const double a = std::pow(10.0, db / 40.0);
    const double w = w0(hz, rate), c = std::cos(w), alpha = std::sin(w) / (2.0 * q);
    return normalise(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a);
}

Biquad high_shelf(double hz, double db, double rate) {
    const double a = std::pow(10.0, db / 40.0);
    const double w = w0(hz, rate), c = std::cos(w);
    const double alpha = std::sin(w) / 2.0 * std::sqrt(2.0);   // shelf slope 1
    const double r = 2.0 * std::sqrt(a) * alpha;
    return normalise(a * ((a + 1) + (a - 1) * c + r), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - r),
                     (a + 1) - (a - 1) * c + r, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - r);
}

void filter_in_place(std::vector<float>& x, std::vector<Biquad> chain) {
    for (Biquad& f : chain) {
        f.z1 = f.z2 = 0.0;
        for (float& v : x) v = static_cast<float>(f.run(v));
    }
}

}  // namespace sonora::analyze::guitar_layer
