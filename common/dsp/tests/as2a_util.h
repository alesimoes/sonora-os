// SPDX-License-Identifier: GPL-3.0-or-later
//
// Helpers shared by the AS-2A audio path's suites: tones, one component's
// amplitude by correlation over whole periods, and a gain measurement that
// starts from a reset state.
#pragma once

#include <cmath>
#include <cstdio>
#include <vector>

#include "sonora/dsp/as2a_audio.h"

namespace as2a_test {

constexpr double kPi = 3.14159265358979323846;

inline double db(double ratio) { return 20.0 * std::log10(ratio); }
inline double from_db(double d) { return std::pow(10.0, d / 20.0); }

// Peak amplitude of the component at `cps` cycles per sample over x[start, start + n);
// n must hold a whole number of its periods.
inline double component(const std::vector<float>& x, int start, int n, double cps) {
    double c = 0.0, s = 0.0;
    for (int k = 0; k < n; ++k) {
        const int i = start + k;
        c += x[static_cast<std::size_t>(i)] * std::sin(2.0 * kPi * cps * i);
        s += x[static_cast<std::size_t>(i)] * std::cos(2.0 * kPi * cps * i);
    }
    return std::hypot(c, s) * 2.0 / n;
}

struct Run {
    std::vector<float> in, out, tap;
};

// A sine of `amp_dbfs` at `cps` through the path from a reset state.
// shunt_ohms <= 0: no shunt input (dark cell).
inline Run run_tone(sonora::dsp::As2aAudioPath& p, double cps, double amp_dbfs, int n, double shunt_ohms = 0.0) {
    Run r;
    const double amp = from_db(amp_dbfs);
    r.in.resize(static_cast<std::size_t>(n));
    r.out.assign(static_cast<std::size_t>(n), 0.0f);
    r.tap.assign(static_cast<std::size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i)
        r.in[static_cast<std::size_t>(i)] = static_cast<float>(amp * std::sin(2.0 * kPi * cps * i));
    std::vector<float> sh;
    if (shunt_ohms > 0.0) sh.assign(static_cast<std::size_t>(n), static_cast<float>(shunt_ohms));
    p.reset();
    p.process(r.in.data(), r.out.data(), n, sh.empty() ? nullptr : sh.data(), r.tap.data());
    return r;
}

// Gain in dB of the tone's component over the last `measure` samples.
inline double tone_gain_db(sonora::dsp::As2aAudioPath& p, double cps, double amp_dbfs, int settle, int measure,
                           double shunt_ohms = 0.0) {
    const Run r = run_tone(p, cps, amp_dbfs, settle + measure, shunt_ohms);
    return db(component(r.out, settle, measure, cps) / from_db(amp_dbfs));
}

}  // namespace as2a_test
