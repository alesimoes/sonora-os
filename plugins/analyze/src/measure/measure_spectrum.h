// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Welch spectrum on the report's 1/6-octave grid and the per-band
// stereo sums (plan finisher.role_rack A1; research note, section 1): Hann
// window, 50 % overlap, mean of the L and R power, integrated over the 58
// bands. The frame is 16384 points (plan 11b) and shrinks to the largest
// power of two the section holds, so a short Learn region still measures.
#pragma once

#include <array>

#include "measure_signal.h"
#include "sonora/analyze/measure/measure_grid.h"

namespace sonora::analyze::measure::detail {

// Sums over the bins of one broad stereo band, in the spectrum's power
// scale (the scale cancels in correlation and side/mid).
struct StereoSums {
    double ll = 0, rr = 0, lr = 0, ss = 0, mm = 0;
};

struct SpectrumStats {
    // Linear power per grid band: the mean of L and R, so a full-scale
    // sine at a band centre reads 0.25 (= 0.5 / 2 channels when only one
    // carries it) or 0.5 when both do.
    std::array<double, kGridBands> band_power{};
    std::array<StereoSums, kStereoBandCount> stereo{};
    long long frames = 0;   // Welch frames averaged; 0 = no section was long enough
};

constexpr int kWelchSize = 16384;
constexpr int kWelchMin = 256;

bool compute_spectrum(const PreparedSignal& signal, SpectrumStats& out, std::string& error);

}  // namespace sonora::analyze::measure::detail
