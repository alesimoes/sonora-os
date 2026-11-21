// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's measurements (ADR-0318 §3, plan S2): a stereo
// buffer in, a MasterDiagnosis out.
//
// - Loudness: common/dsp's meter, ITU-R BS.1770-5 and EBU Tech 3341/3342
//   (integrated with both gates, short-term maximum, loudness range, 4x true
//   peak). The same meter as the ADR-0046 pass, so the two never disagree.
// - Spectrum: Welch's method (P. D. Welch, IEEE Trans. Audio Electroacoust.
//   15(2), 1967), 16384-point Hann frames at 50 % overlap, frames below
//   -70 dBFS RMS left out, summed into 1/3-octave bands (IEC 61260 centres,
//   edges at centre x 2^(+-1/6)). Band power is the power summed over the
//   band's bins, so pink noise reads flat. The shape is anchored on the mean
//   of the 500 Hz to 2 kHz bands, so a mix is judged on its balance and not
//   its level, and compared with the target curve (also anchored there).
// - Mono-sum loss per band: stereo power over the power of the power-
//   preserving mono fold (L + R) / sqrt(2). 0 dB for an in-phase pair, 3 dB
//   for uncorrelated channels, unbounded for an out-of-phase pair. Never
//   negative.
// - Low-end side: side over mid energy below 120 Hz, in dB.
//
// Offline only (sonora-analyze); allocates.
#pragma once

#include <array>
#include <string>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze::master {

constexpr double kLowSideHz = 120.0;

double third_lower_hz(int band) noexcept;
double third_upper_hz(int band) noexcept;

class MasterAnalyser final : public MasterMeasurer {
public:
    // Needs at least one 16384-sample frame and something above -70 dBFS.
    bool measure(const StereoBuffer& audio, const SpectralTarget& curve, MasterDiagnosis& out,
                 std::string& error) override;
};

// The anchored 1/3-octave shape of a buffer (a reference's), with the bands
// the file's rate cannot hold marked invalid.
bool third_octave_shape(const StereoBuffer& audio, std::array<double, kThirdOctaveBands>& shape_db,
                        std::array<bool, kThirdOctaveBands>& valid, std::string& error);

// What the chain's first picks need beyond the diagnosis (plan §1 step 4):
// the short-term level spread of three broad bands (the multiband's reason
// to exist) and the sub-bass excess (the high-pass's).
struct ExtraMeasures {
    // 10th to 90th percentile of the 3 s level of: below 200 Hz, 200 Hz to
    // 2 kHz, above 2 kHz.
    std::array<double, 3> spread_db{};
    // Power below 25 Hz relative to 40-80 Hz, in dB.
    double sub_db = -120.0;
};

bool measure_extras(const StereoBuffer& audio, ExtraMeasures& out, std::string& error);

}  // namespace sonora::analyze::master
