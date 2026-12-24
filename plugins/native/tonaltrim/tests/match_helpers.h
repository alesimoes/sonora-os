// SPDX-License-Identifier: GPL-3.0-or-later
//
// Helpers of the Match-mode tests: deterministic stationary test signals (so a
// measurement has no estimator noise to hide behind) and the realised
// response of a MatchEngine measured the way a host would, with an impulse.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <vector>

#include "signals.h"
#include "sonora/dsp/fft.h"
#include "sonora/tonaltrim/match_engine.h"

namespace mt_test {

using sonora::tonaltrim::MatchEngine;
using sonora::tonaltrim::MatchParams;

// A multisine with the pink 1/f power law over every bin of a period of
// `period` samples (a power of two), random phases from a seeded generator,
// scaled to `rms`. Periodic, so its long-term spectrum is exactly known.
inline std::vector<float> pink_multisine(std::uint32_t period, double rms, std::uint64_t seed) {
    sonora::dsp::RealFft fft;
    fft.prepare(period);
    std::vector<std::complex<double>> spec(period / 2 + 1);
    tt_test::Rng rng(seed);
    for (std::uint32_t k = 1; k < period / 2; ++k)
        spec[k] = std::polar(1.0 / std::sqrt(static_cast<double>(k)), 2.0 * tt_test::kPi * rng.uniform());
    std::vector<double> x(period);
    fft.inverse(spec.data(), x.data());
    double sum2 = 0.0;
    for (double v : x) sum2 += v * v;
    const double k = rms / std::sqrt(sum2 / period);
    std::vector<float> y(period);
    for (std::uint32_t i = 0; i < period; ++i) y[i] = static_cast<float>(x[i] * k);
    return y;
}

// One period of a multisine whose power at f Hz is power(f) over 20 Hz ..
// 20 kHz, random phases from a seeded generator, scaled by `scale` (the
// caller's: two signals that must keep their level against each other take
// the same one). Periodic, so its long-term spectrum is exactly known.
inline std::vector<float> shaped_multisine(std::uint32_t period, double rate, const std::function<double(double)>& power,
                                           double scale, std::uint64_t seed) {
    sonora::dsp::RealFft fft;
    fft.prepare(period);
    std::vector<std::complex<double>> spec(period / 2 + 1);
    tt_test::Rng rng(seed);
    for (std::uint32_t k = 1; k < period / 2; ++k) {
        const double f = k * rate / period;
        const double phase = 2.0 * tt_test::kPi * rng.uniform();
        if (f >= 20.0 && f <= 20000.0) spec[k] = std::polar(std::sqrt(power(f)), phase);
    }
    std::vector<double> x(period);
    fft.inverse(spec.data(), x.data());
    std::vector<float> y(period);
    for (std::uint32_t i = 0; i < period; ++i) y[i] = static_cast<float>(x[i] * scale);
    return y;
}

inline double rms_of(const std::vector<float>& x) {
    double sum2 = 0.0;
    for (const float v : x) sum2 += static_cast<double>(v) * v;
    return std::sqrt(sum2 / static_cast<double>(x.size()));
}

// Equal-amplitude partials at multiples of `spacing_bins` bins of a
// `period`-point grid (period 2^20 at 48 kHz: 1419 bins is 64.99 Hz), Schroeder
// phases so the sum is not a pulse train. Partials j = 1 .. count.
inline std::vector<float> harmonic_series(std::uint32_t period, std::uint32_t spacing_bins, std::uint32_t count,
                                          double rms) {
    sonora::dsp::RealFft fft;
    fft.prepare(period);
    std::vector<std::complex<double>> spec(period / 2 + 1);
    for (std::uint32_t j = 1; j <= count; ++j)
        spec[j * spacing_bins] = std::polar(1.0, -tt_test::kPi * j * (j - 1.0) / count);
    std::vector<double> x(period);
    fft.inverse(spec.data(), x.data());
    double sum2 = 0.0;
    for (double v : x) sum2 += v * v;
    const double k = rms / std::sqrt(sum2 / period);
    std::vector<float> y(period);
    for (std::uint32_t i = 0; i < period; ++i) y[i] = static_cast<float>(x[i] * k);
    return y;
}

// `seconds` of `loop` repeated, through the engine in blocks of `block`
// frames, mono. The output is returned when `out` is given.
inline void run_mono(MatchEngine& e, const std::vector<float>& loop, double seconds, std::uint32_t block,
                     std::vector<float>* out = nullptr) {
    const auto total = static_cast<std::size_t>(seconds * e.geometry().rate);
    std::vector<float> x(block), y(block);
    if (out != nullptr) out->clear();
    for (std::size_t done = 0; done < total;) {
        const auto len = static_cast<std::uint32_t>(std::min<std::size_t>(block, total - done));
        for (std::uint32_t i = 0; i < len; ++i) x[i] = loop[(done + i) % loop.size()];
        const float* in[1] = {x.data()};
        float* o[1] = {y.data()};
        e.process(in, o, len);
        if (out != nullptr) out->insert(out->end(), y.begin(), y.begin() + len);
        done += len;
    }
}

inline void run_silence(MatchEngine& e, double seconds) { run_mono(e, std::vector<float>(1, 0.0f), seconds, 512); }

// The response the engine realises now, in dB at each frequency: silence to
// flush the convolver, a unit impulse, the first `taps` output samples, an FFT
// zero-padded to 2^16. The caller has set update_seconds long enough that no
// design lands during the measurement.
inline std::vector<double> realised_db(MatchEngine& e, const std::vector<double>& hz) {
    const std::uint32_t taps = e.geometry().taps;
    run_silence(e, (taps + 2.0 * e.geometry().analysis_n) / e.geometry().rate);
    std::vector<float> imp(2048, 0.0f);
    imp[0] = 1.0f;
    std::vector<float> h;
    std::vector<float> y(2048);
    for (std::uint32_t done = 0; done < taps; done += 2048) {
        const float* in[1] = {imp.data()};
        float* o[1] = {y.data()};
        e.process(in, o, 2048);
        h.insert(h.end(), y.begin(), y.end());
        imp[0] = 0.0f;
    }
    constexpr std::uint32_t kFft = 1u << 16;
    sonora::dsp::RealFft fft;
    fft.prepare(kFft);
    std::vector<double> padded(kFft, 0.0);
    for (std::uint32_t i = 0; i < taps; ++i) padded[i] = h[i];
    std::vector<std::complex<double>> spec(kFft / 2 + 1);
    fft.forward(padded.data(), spec.data());
    std::vector<double> db(hz.size());
    for (std::size_t i = 0; i < hz.size(); ++i) {
        const auto bin = static_cast<std::size_t>(std::lround(hz[i] * kFft / e.geometry().rate));
        db[i] = 20.0 * std::log10(std::max(std::abs(spec[std::min<std::size_t>(bin, kFft / 2)]), 1e-12));
    }
    return db;
}

}  // namespace mt_test
