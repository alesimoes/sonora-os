// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic stand-ins for a vocal stem's bleed then a phrase, for the onset
// tests (test_onset_after_bleed): seeded, closed-form, no recording.
//   - the bleed: pink noise (Kellett's economy filter on an LCG) at a given
//     RMS, as a stem's spill from the room under a muted singer;
//   - the phrase: a speech-like burst train: a voiced harmonic series (f0
//     150 Hz with a slow 0.7 Hz drift, 1/k harmonics with two formant
//     bumps near 800 Hz and 2.5 kHz) cut into 180 ms syllables at 4.5 a
//     second, each opened by a short noise consonant, with a 0.4 s breath
//     every 2 s.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "classic_render.h"
#include "sonora/dsp/loudness.h"

namespace onset_test {

using classic_test::kPi;
using classic_test::kRate;
using classic_test::Lcg;

inline std::vector<float> pink(double seconds, double rms_dbfs, std::uint64_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kRate);
    std::vector<float> x(n);
    Lcg rng(seed);
    double b0 = 0.0, b1 = 0.0, b2 = 0.0, sum = 0.0;
    std::vector<double> v(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double w = rng.next();
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        v[i] = b0 + b1 + b2 + w * 0.1848;
        sum += v[i] * v[i];
    }
    const double k = n == 0 ? 0.0 : std::pow(10.0, rms_dbfs / 20.0) / std::sqrt(sum / static_cast<double>(n));
    for (std::size_t i = 0; i < n; ++i) x[i] = static_cast<float>(k * v[i]);
    return x;
}

// The phrase alone, its voiced syllables at about `rms_dbfs` RMS.
inline std::vector<float> phrase(double seconds, double rms_dbfs) {
    const auto n = static_cast<std::size_t>(seconds * kRate);
    std::vector<float> x(n);
    Lcg rng(99);
    double phase = 0.0;
    const double syllable = 1.0 / 4.5, voiced = 0.18;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kRate;
        const double f0 = 150.0 + 20.0 * std::sin(2.0 * kPi * 0.7 * t);
        phase += 2.0 * kPi * f0 / kRate;
        if (phase > 2.0 * kPi) phase -= 2.0 * kPi;
        const double breath = std::fmod(t, 2.0);
        const double u = std::fmod(t, syllable);
        const double noise = rng.next();
        if (breath >= 1.6 || u >= voiced) continue;
        double v = 0.0;
        for (int k = 1; k <= 25; ++k) {
            const double f = k * f0;
            const double a = (1.0 + 2.0 * std::exp(-std::pow((f - 800.0) / 300.0, 2.0)) +
                              std::exp(-std::pow((f - 2500.0) / 500.0, 2.0))) / k;
            v += a * std::sin(k * phase);
        }
        const double env = std::pow(std::sin(kPi * u / voiced), 2.0);
        const double consonant = u < 0.02 ? 0.5 * noise * (1.0 - u / 0.02) : 0.0;
        x[i] = static_cast<float>(env * v * 0.25 + consonant);
    }
    // Scaled on the voiced samples' RMS, so the level is the syllables'.
    double sum = 0.0;
    std::size_t on = 0;
    for (float s : x)
        if (s != 0.0f) sum += static_cast<double>(s) * s, ++on;
    const double k = on == 0 ? 0.0 : std::pow(10.0, rms_dbfs / 20.0) / std::sqrt(sum / static_cast<double>(on));
    for (float& s : x) s = static_cast<float>(k * s);
    return x;
}

// `bleed_s` of bleed, then `phrase_s` of the phrase with the bleed going on
// under it (the spill does not stop when the singer starts).
inline std::vector<float> bleed_then_phrase(double bleed_s, double phrase_s, double bleed_dbfs = -58.0,
                                            double phrase_dbfs = -16.0) {
    std::vector<float> x = pink(bleed_s + phrase_s, bleed_dbfs, 7);
    const std::vector<float> p = phrase(phrase_s, phrase_dbfs);
    const auto at = static_cast<std::size_t>(bleed_s * kRate);
    for (std::size_t i = 0; i < p.size() && at + i < x.size(); ++i) x[at + i] += p[i];
    return x;
}

// BS.1770 integrated loudness of a mono signal.
inline double integrated_lufs(const std::vector<float>& x) {
    sonora::dsp::LoudnessMeter m;
    m.prepare(kRate, 1, nullptr, false);
    const float* p[1] = {x.data()};
    m.process(p, static_cast<std::uint32_t>(x.size()));
    return m.integrated_lufs();
}

}  // namespace onset_test
