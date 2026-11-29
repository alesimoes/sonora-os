// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the two Finisher suites (finisher, finisher_track) measure alike:
// the processor as a host sees it. The core's own behaviour is tested
// without a host in test_*.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "sonora/measure/measure.h"

namespace sonora::native::suites::finisher_checks {

using measure::Chans;
using measure::Config;
using measure::Suite;

constexpr double kFs = 48000.0;

// The tonal corrector's memory is 3 s: the steady state needs a few of them.
inline double settle_seconds() { return measure::quick() ? 8.0 : 16.0; }

inline Chans run(Suite& s, const Config& c, const Chans& x, std::uint32_t block = 128, double* latency = nullptr) {
    auto p = s.make();
    measure::apply(*p, c);
    p->prepare(kFs, block, static_cast<std::uint32_t>(x.size()));
    if (latency != nullptr) *latency = static_cast<double>(p->latency());
    measure::RenderOptions opt;
    opt.block = block;
    return measure::render(*p, x, {}, opt);
}

// Gain of an octave band of y over x, in dB, from `from` on.
inline double band_gain_db(const std::vector<float>& x, const std::vector<float>& y, double band_hz, std::size_t from) {
    const auto bx = measure::octave_band(x, kFs, band_hz), by = measure::octave_band(y, kFs, band_hz);
    double sx = 0.0, sy = 0.0;
    for (std::size_t i = from; i < bx.size(); ++i) {
        sx += bx[i] * bx[i];
        sy += by[i] * by[i];
    }
    return 10.0 * std::log10(sy / sx);
}

inline double worst_band_gain(const Chans& x, const Chans& y, std::size_t from) {
    double worst = 0.0;
    for (double b : {63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0})
        worst = std::fmax(worst, std::fabs(band_gain_db(x[0], y[0], b, from)));
    return worst;
}

// `off`: every amount at 0. The output is the input delayed by the latency.
inline void identity(Suite& s, const Config& off) {
    for (std::uint32_t channels : {2u, 1u}) {
        const Chans x = measure::noise(kFs, -6.0, 2.0, 3, channels);
        double latency = 0.0;
        const Chans y = run(s, off, x, 128, &latency);
        const auto lat = static_cast<std::size_t>(latency);
        double worst = 0.0;
        for (std::size_t c = 0; c < channels; ++c)
            for (std::size_t i = lat; i < x[c].size(); ++i)
                worst = std::fmax(worst, std::fabs(static_cast<double>(y[c][i]) - x[c][i - lat]));
        s.check_le("every amount 0: |out - input delayed by the latency|, " + std::to_string(channels) + " ch", worst,
                   s.bar("identity_abs"), "abs", "latency " + std::to_string(lat));
    }
}

// `spectral_only`: Amount 100 and every other stage off. White noise is far
// from any target, so the corrector saturates; the output stays inside the
// Range.
inline void range_ceiling(Suite& s, const Config& spectral_only) {
    const Chans x = measure::noise(kFs, -12.0, settle_seconds(), 5);
    const std::size_t from = x[0].size() / 2;
    for (double range : {6.0, 2.0}) {
        Config c = spectral_only;
        c.push_back({"range", static_cast<float>(range)});
        const Chans y = run(s, c, x);
        const double worst = worst_band_gain(x, y, from);
        s.check_le("range " + std::to_string(range) + " dB on white noise: worst octave-band |gain| - range",
                   worst - range, s.bar("ceiling_excess_db"), "dB", "worst band " + std::to_string(worst) + " dB");
        if (range == 6.0)
            s.check("range 6 dB on white noise: the correction acts (largest band move)", worst, s.bar("acts_min_db"),
                    worst >= s.bar("acts_min_db"), "dB");
    }
}

// Play = bounce: the output is a function of the stream, not of the block.
inline void block_independence(Suite& s, const Config& c) {
    const Chans x = measure::noise(kFs, -12.0, 2.0, 7);
    const Chans ref = run(s, c, x, 128);
    double worst = 0.0;
    for (std::uint32_t b : {32u, 127u, 512u}) {
        const Chans y = run(s, c, x, b);
        for (std::size_t ch = 0; ch < 2; ++ch)
            for (std::size_t i = 0; i < x[ch].size(); ++i)
                worst = std::fmax(worst, std::fabs(static_cast<double>(y[ch][i]) - ref[ch][i]));
    }
    s.check_le("blocks of 32, 127 and 512 against 128: max |difference|", worst, s.bar("block_diff"), "abs");
}

inline double power_db(const std::vector<float>& y, std::size_t from) {
    double sum = 0.0;
    for (std::size_t i = from; i < y.size(); ++i) sum += static_cast<double>(y[i]) * y[i];
    return 10.0 * std::log10(sum / static_cast<double>(y.size() - from) + 1e-30);
}

// Level match: the wet path's 3 s power follows the dry one's.
inline void level_match(Suite& s, const Config& spectral_only) {
    const double seconds = settle_seconds() + 4.0;
    const Chans x = measure::noise(kFs, -12.0, seconds, 13);
    const std::size_t from = x[0].size() - static_cast<std::size_t>(3.0 * kFs);
    const double dry = power_db(x[0], from);
    Config on = spectral_only;
    on.push_back({"match", 1.0f});
    const double off_db = power_db(run(s, spectral_only, x)[0], from) - dry;
    const double on_db = power_db(run(s, on, x)[0], from) - dry;
    s.check("level match off: white noise changes level (the test is meaningful)", std::fabs(off_db),
            s.bar("match_off_min_db"), std::fabs(off_db) >= s.bar("match_off_min_db"), "dB");
    s.check_le("level match on: |wet power - dry power| over the last 3 s", std::fabs(on_db), s.bar("match_db"), "dB",
               "off: " + std::to_string(off_db) + " dB");
}

}  // namespace sonora::native::suites::finisher_checks
