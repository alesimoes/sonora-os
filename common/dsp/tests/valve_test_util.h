// SPDX-License-Identifier: GPL-3.0-or-later
//
// Measurements shared by the valve stage tests: single-bin DFTs on a
// window that holds a whole number of periods, so no window function is
// needed and no leakage blurs the numbers.
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

#include "sonora/dsp/math.h"

namespace valve_test {

// |X(f)| of x[from, from + n) at frequency f (Hz), normalised so a sine of
// amplitude A reads A.
inline double bin_amplitude(const std::vector<float>& x, std::size_t from, std::size_t n, double f,
                            double fs) {
    double re = 0.0, im = 0.0;
    const double w = sonora::dsp::kTwoPi * f / fs;
    for (std::size_t i = 0; i < n; ++i) {
        const double v = x[from + i];
        re += v * std::cos(w * static_cast<double>(i));
        im -= v * std::sin(w * static_cast<double>(i));
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(n);
}

inline double db(double ratio) { return 20.0 * std::log10(ratio > 1e-300 ? ratio : 1e-300); }

// The plan's alias metric (plugins.valve_drive §5): a 5 kHz sine at
// 48 kHz, inharmonic energy from 1 to 20 kHz re the fundamental, in dBc.
// 5 kHz at 48 kHz repeats every 48 samples, so every harmonic and every
// alias lands on a multiple of 1 kHz; the inharmonic ones are those not
// a multiple of 5 kHz. `y` must hold at least 0.6 s; the last 0.1 s is read.
inline double alias_dbc(const std::vector<float>& y) {
    const double fs = 48000.0;
    const std::size_t n = 4800, from = y.size() - n;
    const double fund = bin_amplitude(y, from, n, 5000.0, fs);
    double inh = 0.0;
    for (int k = 1; k <= 20; ++k) {
        if (k % 5 == 0) continue;
        const double a = bin_amplitude(y, from, n, 1000.0 * k, fs);
        inh += a * a;
    }
    return 10.0 * std::log10((inh > 1e-300 ? inh : 1e-300) / (fund * fund));
}

inline std::vector<float> sine(double f, double amp, double fs, std::size_t n) {
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(amp * std::sin(sonora::dsp::kTwoPi * f * static_cast<double>(i) / fs));
    return x;
}

}  // namespace valve_test
