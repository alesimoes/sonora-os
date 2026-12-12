// SPDX-License-Identifier: GPL-3.0-or-later
//
// The harmonics of a static waveshaper (ADR-0272, slice D): feed one period
// of a sine through f and take the Fourier coefficients of the result. A
// model calls it from harmonics(), off the audio thread, so the 512-sample
// period and its 8 sums cost nothing that matters. Stack only, no allocation.
//
// 512 points per period resolve the 8th harmonic of any curve here exactly
// enough (the aliasing of the DFT of a band-limited-enough shaper is below
// the 90 dB floor the graph draws); the tests compare the numbers with what
// the processor measures.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/native/response.h"

namespace sonora::native {

inline constexpr std::uint32_t kHarmonicsPeriod = 512;

// amp[k - 1] for k = 1 .. count: the amplitude of harmonic k of one period of
// `y`, n samples (the DFT bin k, so the period must be exactly n samples;
// a stateful model, tape or a transformer core, runs a few periods to settle
// and hands over the last).
inline void period_harmonic_amplitudes(const double* y, std::uint32_t n, double* amp, std::uint32_t count) noexcept {
    constexpr double kTwoPi = 6.28318530717958647692;
    for (std::uint32_t k = 1; k <= count; ++k) {
        double re = 0.0, im = 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double t = kTwoPi * double(k) * double(i) / double(n);
            re += y[i] * std::cos(t);
            im += y[i] * std::sin(t);
        }
        amp[k - 1] = 2.0 * std::sqrt(re * re + im * im) / double(n);
    }
}

// The same for a static waveshaper: one period of f(a sin t).
template <class F>
void sine_harmonic_amplitudes(F&& f, double a, double* amp, std::uint32_t count) noexcept {
    constexpr double kTwoPi = 6.28318530717958647692;
    double y[kHarmonicsPeriod];
    for (std::uint32_t i = 0; i < kHarmonicsPeriod; ++i)
        y[i] = f(a * std::sin(kTwoPi * double(i) / kHarmonicsPeriod));
    period_harmonic_amplitudes(y, kHarmonicsPeriod, amp, count);
}

// For a model that runs a stateful chain (hysteresis, a transformer core):
// `step(x)` maps one input sample to one output sample. Runs `warm` periods of
// a sine of peak `a`, `n` samples each, to let the state settle onto its
// steady loop, then writes the next period to `out`.
template <class Step>
void settled_sine_period(Step&& step, double a, std::uint32_t n, std::uint32_t warm, double* out) noexcept {
    constexpr double kTwoPi = 6.28318530717958647692;
    for (std::uint32_t p = 0; p <= warm; ++p) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const double y = step(a * std::sin(kTwoPi * double(i) / double(n)));
            if (p == warm) out[i] = y;
        }
    }
}

// `y` (one period of n samples) with every harmonic above `max_harmonic`
// removed (a brick-wall in the period's own DFT, the mean kept). A model whose
// processor ends in an oversampler's down filter reads its peak from this: a
// clipped tone's flat top rings through the band limit (Gibbs, up to ~9 %
// over a square wave's level), and the peak of the unfiltered period misses it.
// O(n * max_harmonic) trigonometry, off the audio thread; `out` may be `y`.
inline void band_limit_period(const double* y, std::uint32_t n, std::uint32_t max_harmonic, double* out) noexcept {
    constexpr double kTwoPi = 6.28318530717958647692;
    double re[64], im[64], mean = 0.0;
    const std::uint32_t top = max_harmonic < 64 ? max_harmonic : 63;
    for (std::uint32_t k = 1; k <= top; ++k) {
        re[k] = im[k] = 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double t = kTwoPi * double(k) * double(i) / double(n);
            re[k] += y[i] * std::cos(t);
            im[k] += y[i] * std::sin(t);
        }
    }
    for (std::uint32_t i = 0; i < n; ++i) mean += y[i];
    mean /= double(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        double v = mean;
        for (std::uint32_t k = 1; k <= top; ++k) {
            const double t = kTwoPi * double(k) * double(i) / double(n);
            v += 2.0 / double(n) * (re[k] * std::cos(t) + im[k] * std::sin(t));
        }
        out[i] = v;
    }
}

// Harmonics 2 .. n + 1 as dB relative to `fundamental` (the output's own
// fundamental, which the caller may have mixed with a dry path), floored.
inline void harmonics_to_db(const double* amp_from_2, double fundamental, float* db,
                            std::uint32_t n) noexcept {
    for (std::uint32_t i = 0; i < n; ++i) {
        const double r = fundamental > 1e-12 ? amp_from_2[i] / fundamental : 0.0;
        double d = r > 1e-12 ? 20.0 * std::log10(r) : double(kHarmonicsFloorDb);
        if (!(d > double(kHarmonicsFloorDb))) d = double(kHarmonicsFloorDb);
        db[i] = static_cast<float>(d);
    }
}

}  // namespace sonora::native
