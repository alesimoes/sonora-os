// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the AS De-Hum suite's files share (ADR-0370).
#pragma once

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "hum_signals.h"
#include "sonora/measure/measure.h"
#include "sonora/native/dehum.h"
#include "sonora/native/processor_base.h"

namespace sonora::native::suites::dehum_tests {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;

// A fresh processor with the config applied, prepared stereo (or mono).
inline std::unique_ptr<Processor> make_prepared(Suite& s, const Config& cfg, double fs = kFs, std::uint32_t ch = 2) {
    auto p = s.make();
    measure::apply(*p, cfg);
    p->prepare(fs, 128, ch);
    return p;
}

// The signal's mix on `ch` channels; with `right_guitar_only` the right
// channel carries the guitar alone (a channel with no hum on it).
inline Chans to_chans(const humtest::Signal& sig, std::uint32_t ch = 2, bool right_guitar_only = false) {
    Chans x(ch, std::vector<float>(sig.size()));
    for (std::size_t i = 0; i < sig.size(); ++i) {
        for (std::uint32_t c = 0; c < ch; ++c) {
            x[c][i] = (c == 1 && right_guitar_only) ? static_cast<float>(sig.guitar[i]) : sig.mix(i);
        }
    }
    return x;
}

inline double db(double x) { return 20.0 * std::log10(std::max(x, 1e-300)); }

// Level of the component of y at `hz` over [from, to), Hann-windowed.
inline double tone_level(const std::vector<float>& y, double hz, double fs, std::size_t from, std::size_t to) {
    double sr = 0.0, si = 0.0, sw = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        const double u = static_cast<double>(i - from) / static_cast<double>(to - from);
        const double w = 0.5 - 0.5 * std::cos(2.0 * humtest::kPi * u);
        const double ph = 2.0 * humtest::kPi * hz * static_cast<double>(i) / fs;
        sr += w * y[i] * std::cos(ph);
        si += w * y[i] * std::sin(ph);
        sw += w;
    }
    return 2.0 * std::hypot(sr, si) / sw;
}

void removal(Suite& s);      // suite_removal.cpp: reduction, drift, Auto, stereo, Notch
void preservation(Suite& s); // suite_notes.cpp: notes, attacks, null
void control(Suite& s);      // suite_control.cpp: Mains change, Learn
void real_stem(Suite& s);    // suite_wav.cpp: SONORA_DEHUM_WAV, off by default

}  // namespace sonora::native::suites::dehum_tests
