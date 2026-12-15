// SPDX-License-Identifier: GPL-3.0-or-later
//
// The matching filter's description (ADR-0379 §5): a gain in dB for every bin
// of a 131072-point real FFT at the session rate (0.366 Hz a line at 48 kHz),
// limited to -24..+12 dB. It is data, not a filter: filter_design.h makes the
// impulse response, sidecar.h writes it. Neutral, standard C++17, offline.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sonora::spectral_match {

constexpr std::uint32_t kFftSize = 131072;
constexpr std::size_t kBins = kFftSize / 2 + 1;
constexpr double kMinGainDb = -24.0;
constexpr double kMaxGainDb = 12.0;

struct GainCurve {
    double sample_rate = 48000.0;
    std::vector<float> gain_db;  // kBins values, bin k at k * sample_rate / kFftSize Hz

    double bin_hz() const { return sample_rate / double(kFftSize); }
    bool valid() const;          // kBins values, finite, inside the limits
};

GainCurve flat_curve(double sample_rate);

// Power per bin of `x` (Welch: Hann, kFftSize, 50 % overlap), mean square per
// line summed over the one-sided spectrum to the signal's mean square. False
// when x is shorter than one frame.
bool power_spectrum(const std::vector<float>& x, std::vector<double>& power);

// Power in dB per bin, smoothed over `octave_fraction` of an octave (a window of
// at least one bin: below the frequency where a fraction is one bin the
// resolution is the bin's). Floors at -200 dB.
std::vector<double> smoothed_db(const std::vector<double>& power, double sample_rate, double octave_fraction);

// Clamps to the limits. Returns how many bins it had to clamp.
std::size_t clamp_curve(GainCurve& g);

}  // namespace sonora::spectral_match
