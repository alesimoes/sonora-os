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

// amp[k - 1] for k = 1 .. count: the amplitude of harmonic k of f(a sin t).
template <class F>
void sine_harmonic_amplitudes(F&& f, double a, double* amp, std::uint32_t count) noexcept {
    constexpr double kTwoPi = 6.28318530717958647692;
    double y[kHarmonicsPeriod];
    for (std::uint32_t i = 0; i < kHarmonicsPeriod; ++i)
        y[i] = f(a * std::sin(kTwoPi * double(i) / kHarmonicsPeriod));
    for (std::uint32_t k = 1; k <= count; ++k) {
        double re = 0.0, im = 0.0;
        for (std::uint32_t i = 0; i < kHarmonicsPeriod; ++i) {
            const double t = kTwoPi * double(k) * double(i) / kHarmonicsPeriod;
            re += y[i] * std::cos(t);
            im += y[i] * std::sin(t);
        }
        amp[k - 1] = 2.0 * std::sqrt(re * re + im * im) / kHarmonicsPeriod;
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
