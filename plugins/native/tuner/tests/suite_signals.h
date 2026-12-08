// SPDX-License-Identifier: GPL-3.0-or-later
//
// Signals and estimators shared by suite_release.cpp and suite_follow.cpp.
// voice() and est_hz() are the same as suite.cpp's own (which is past the
// size it may grow to and is not touched here).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/dsp/math.h"

namespace sonora::native::suites::tuner_test {

inline std::string fmt(const char* f, double a, double b = 0.0, double c = 0.0) {
    char buf[240];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

inline double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

// A voice-like harmonic tone: harmonics 1..24 with amplitude 1 / h and fixed
// phases, peak `peak_dbfs`, faded in over 10 ms. The fundamental follows
// f0(t) (Hz), the phase integrated in double.
template <class F0>
std::vector<float> voice(double fs, double seconds, F0&& f0, double peak_dbfs) {
    const auto n = static_cast<std::size_t>(seconds * fs);
    std::vector<double> v(n);
    double phase = 0.0, top = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double f = f0(static_cast<double>(i) / fs);
        phase += dsp::kTwoPi * f / fs;
        double sum = 0.0;
        for (int h = 1; h <= 24 && h * f <= 0.45 * fs; ++h) sum += std::sin(h * phase + 0.7 * h * h) / h;
        v[i] = sum * std::min(1.0, static_cast<double>(i) / (0.01 * fs));
        top = std::max(top, std::fabs(sum));
    }
    const double g = std::pow(10.0, peak_dbfs / 20.0) / top;
    std::vector<float> y(n);
    for (std::size_t i = 0; i < n; ++i) y[i] = static_cast<float>(v[i] * g);
    return y;
}

// Frequency of the strongest component within +-100 cents of `guess` in
// y[from, from + n): the peak of the Hann-windowed DFT, by golden-section
// search. Independent of the processor's own detector. A component at or
// past an end of the range reads as that end.
inline double est_hz(const std::vector<float>& y, std::size_t from, std::size_t n, double fs, double guess) {
    std::vector<double> w(n);
    for (std::size_t i = 0; i < n; ++i)
        w[i] = (0.5 - 0.5 * std::cos(dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(n))) * y[from + i];
    auto mag = [&](double f) {
        const double d = dsp::kTwoPi * f / fs;
        const double cd = std::cos(d), sd = std::sin(d);
        double c = 1.0, s = 0.0, re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            re += w[i] * c;
            im -= w[i] * s;
            const double nc = c * cd - s * sd;
            s = s * cd + c * sd;
            c = nc;
        }
        return re * re + im * im;
    };
    double lo = guess * std::pow(2.0, -100.0 / 1200.0), hi = guess * std::pow(2.0, 100.0 / 1200.0);
    const double phi = 0.6180339887498949;
    double x1 = hi - phi * (hi - lo), x2 = lo + phi * (hi - lo);
    double f1 = mag(x1), f2 = mag(x2);
    for (int it = 0; it < 26; ++it) {
        if (f1 > f2) {
            hi = x2;
            x2 = x1;
            f2 = f1;
            x1 = hi - phi * (hi - lo);
            f1 = mag(x1);
        } else {
            lo = x1;
            x1 = x2;
            f1 = f2;
            x2 = lo + phi * (hi - lo);
            f2 = mag(x2);
        }
    }
    return 0.5 * (lo + hi);
}

// The largest departure (dB, either way) from `ref` of y's RMS over a
// sliding window of `win` samples, for windows ending in [from, to).
// Needs from >= win.
inline double worst_envelope_db(const std::vector<float>& y, std::size_t from, std::size_t to, std::size_t win, double ref) {
    double acc = 0.0, worst = 0.0;
    for (std::size_t i = from + 1 - win; i < to; ++i) {
        acc += static_cast<double>(y[i]) * y[i];
        if (i < from) continue;
        const double rms = std::sqrt(std::max(acc, 0.0) / static_cast<double>(win));
        worst = std::max(worst, std::fabs(20.0 * std::log10(std::max(rms, 1e-12) / ref)));
        const double old = y[i + 1 - win];
        acc -= old * old;
    }
    return worst;
}

}  // namespace sonora::native::suites::tuner_test
