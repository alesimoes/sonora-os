// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance measures on a spectrogram (ADR-0315 §2), shared by the
// real extractor and by the search's surrogate model so the two read the
// same numbers the same way:
// - long-term spectrum: mean band energy over the windows within 50 dB of the
//   loudest (silence does not pull the average), each band in dB against the
//   eight bands' sum, so the figure is shape, not level;
// - band dynamics: P95 - P10 of the band's level over those windows, dB;
// - band crest: the loudest frame's band energy over the mean, dB;
// - masking: per pair of tracks and ERB band, the frames where both are
//   active and within 6 dB of each other (Ronan et al., arXiv 1803.09960,
//   read symmetrically, as the MDPI Signals 2024 paper does).
// Every measure is a ratio, so the -23 LUFS normalisation of the contract
// changes none of them; the extractor reports the loudness it measured.
// Offline only; allocates.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "mb_spectrogram.h"

namespace sonora::analyze::mixbalance {

constexpr double kGateRel = 1e-5;         // 50 dB under the loudest window
constexpr double kFloorRel = 1e-8;        // a band 80 dB under the total is floored there
constexpr double kMaskActiveDb = 30.0;    // active: within 30 dB of the track's own loudest band-frame
constexpr double kMaskFloorMinDb = -80.0; // and above this absolute level (E, not full scale)
constexpr std::size_t kMinWindows = 8;
constexpr int kMinCoActive = 8;
constexpr double kMinCellFraction = 0.02;

double percentile(std::vector<double> v, double p);  // p in [0, 1], linear interpolation
double db10(double power);

// Windows within kGateRel of the loudest.
std::vector<char> gate_windows(const std::vector<double>& total);

MixBandSet spectrum_of(const std::vector<double>& e, const std::vector<char>& use);
MixBandSet dynamics_of(const std::vector<double>& e, const std::vector<char>& use);
MixBandSet band_crest_of(const Spectrogram& s);

// ---- masking -----------------------------------------------------------------

// A track's ERB band levels in dB. `floor_db` is the level under which a
// band-frame does not count as the track playing: 30 dB under its own loudest
// one, so the Hann skirt of a partial in the next band is not a second
// instrument.
struct LevelTable {
    std::size_t frames = 0;
    std::vector<float> db;  // frames x kMaskingBands
    float floor_db = float(kMaskFloorMinDb);
};
LevelTable level_table(const Spectrogram& s);

struct CellStats {
    int both = 0;
    int contested = 0;
    double inside = 0.0;  // sum of (window - |gap|) over the contested frames
    double gap_sum = 0.0; // sum of signed (a - b) over the frames where both are active
};

// Band `k` of tracks a and b with `da`, `db` dB added to them (an eq's gain
// there). Activity is judged on the levels as recorded, so a cut cannot clear
// a cell by pushing a track under its floor; the gap is the adjusted one.
CellStats cell_stats(const LevelTable& a, const LevelTable& b, int k, float da, float db);

// The contested cells of every pair, masker = the louder of the two on
// average over the frames both are active.
void masking_cells(const std::vector<std::string>& ids, const std::vector<Spectrogram>& tracks, std::vector<MaskingCell>& out);

}  // namespace sonora::analyze::mixbalance
