// SPDX-License-Identifier: GPL-3.0-or-later
//
// The spectral families of the tone features (ADR-0309 §2): the fine
// 1/12-octave long-term spectrum, the fizz measures that read the same
// spectrum above 5 kHz, and the MFCC statistics. Offline only.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/analyze/tone_features.h"

namespace sonora::analyze::tonematch {

// Welch's long-term power spectrum (P. D. Welch, IEEE Trans. Audio
// Electroacoust. 15(2), 1967): Hann frames of kLongTermFft with 50 % overlap,
// the frames quieter than 50 dB under the loudest left out so the gaps
// between notes do not dominate. 1.46 Hz bins: the lowest 1/12-octave band
// (80 Hz, 4.6 Hz wide) still holds three.
constexpr std::uint32_t kLongTermFft = 32768;

struct LongTermSpectrum {
    std::vector<double> power;  // bins 0 .. N/2, mean |X|^2 / sum(w^2)
    double bin_hz = 0.0;
    bool valid = false;
};

LongTermSpectrum long_term_spectrum(const std::vector<float>& x, double rate);

// 80 bands from 80 Hz, dB; a band 80 dB under the loudest is floored there
// so an empty band cannot dominate the RMS distance.
void fill_fine_spectrum(const LongTermSpectrum& s, FeatureValue& fine_db);

// Flatness (geometric over arithmetic mean of the power) of 5-12 kHz, and
// that range's level against the whole spectrum from 20 Hz.
void fill_fizz(const LongTermSpectrum& s, FeatureValue& flatness, FeatureValue& level_db);

// Mean then standard deviation of MFCC 1-13 over the frames within 40 dB of
// the loudest (40 mel filters, 80 Hz to 10 kHz, DCT-II; Davis and
// Mermelstein, IEEE TASSP 28(4), 1980). Invalid under 8 such frames.
void fill_mfcc(const std::vector<float>& x, double rate, FeatureValue& mfcc);

}  // namespace sonora::analyze::tonematch
