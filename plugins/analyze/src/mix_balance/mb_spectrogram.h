// SPDX-License-Identifier: GPL-3.0-or-later
//
// The short-time spectrum every Mix Balance measure reads (ADR-0315 §2): one
// Hann-windowed 4096-point frame every 2048 samples (85 ms, hop 43 ms at
// 48 kHz), summed into the eight bands of the metric and the 41 ERB bands of
// the masking measure. Band energies are |X|^2 / sum(w^2) over the bins whose
// centre lies in the band (P. D. Welch, IEEE Trans. Audio Electroacoust.
// 15(2), 1967), so a band's mean square is 2/N times its energy. A "400 ms"
// window is ten frames at a hop of five (427 ms): the band level of the
// dynamics measure. Offline only; allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/analyze/mix_balance_features.h"

namespace sonora::analyze::mixbalance {

constexpr std::uint32_t kFft = 4096;
constexpr std::uint32_t kHop = 2048;
constexpr std::size_t kWinFrames = 10;
constexpr std::size_t kWinHop = 5;
// Band energy to the mean square of the band's signal.
constexpr double kEnergyToMeanSquare = 2.0 / double(kFft);

struct Spectrogram {
    double rate = 48000.0;
    std::size_t frames = 0;
    std::vector<float> erb;    // frames x kMaskingBands
    std::vector<float> band8;  // frames x kMixBands
    std::vector<float> total;  // frames: the eight bands summed
    bool valid() const { return frames > 0; }
};

// False on an empty signal or a rate too low to hold the metric's bands.
bool compute_spectrogram(const std::vector<float>& x, double rate, Spectrogram& out);

// Mean band energy of each window of kWinFrames frames, in doubles because
// the surrogate model adds and scales them.
struct BandWindows {
    std::size_t windows = 0;
    std::vector<double> e;      // windows x kMixBands
    std::vector<double> total;  // windows
};
BandWindows band_windows(const Spectrogram& s);

// The ERB band (0 .. kMaskingBands - 1) and 8-band index holding `hz`; -1
// when outside.
int erb_band_of(double hz);
int mix_band_of(double hz);
double erb_band_centre_hz(int b);

}  // namespace sonora::analyze::mixbalance
