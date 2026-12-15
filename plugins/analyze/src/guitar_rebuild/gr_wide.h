// SPDX-License-Identifier: GPL-3.0-or-later
//
// The spectral match's own target over the whole guitar range (owner,
// 2026-12-15): 25 Hz-16 kHz at 1/96 octave, measured by the same code as the
// fine curve (gr_fine.h). It differs from the proposal's fine target on three
// counts, each of which held the match to about 80 Hz-9 kHz before:
//   - the grid is 25 Hz-16 kHz, not the contract's 80 Hz-10 kHz display grid;
//   - no taper below 150 Hz: the deviation is whole from the lowest band;
//   - no +/-kMaxRebuildTargetDb clamp per band (that limit is the contract's,
//     for the six region figures): a band asks what the reference has, and
//     what the filter's -24..+12 dB cannot give is reported, never hidden.
// A band where the reference or the guitar is more than kWideFloorDb under its
// own peak has nothing to match: it is left at the guitar's level (flat gain)
// and reported. The proposal's curves stay on the contract's grid
// (to_display_grid). Offline only; allocates.
#pragma once

#include <utility>
#include <vector>

#include "gr_fine.h"

namespace sonora::analyze::guitar_rebuild {

constexpr double kWideLowHz = 25.0;
constexpr double kWideHighHz = 16000.0;
constexpr double kWideFloorDb = kFineDeadDb;  // under the signal's own peak, both signals
constexpr double kWideEdgeOctaves = 0.5;      // the deviation fades to none this far outside the range

bool measure_wide(const StereoBuffer& in, bool weight_side, FineCurve& out, std::string& error);

// The reference per band where both carry signal, the guitar's own elsewhere
// (`live` says which); unclamped.
FineCurve wide_target(const FineCurve& reference, const FineCurve& current);

// target - current per band, 0 where the target is not live.
std::vector<double> wide_deviation(const FineCurve& target, const FineCurve& current);

// Runs of bands that are not live, as [low_hz, high_hz].
std::vector<std::pair<double, double>> wide_floor_runs(const FineCurve& target);

// Per FFT bin of the spectral match (common/spectral_match) by linear
// interpolation along log frequency on `hz`; outside the grid it fades to 0
// over kWideEdgeOctaves, so the filter is never asked for a step at the edge.
std::vector<double> bins_from_curve(const std::vector<double>& hz, const std::vector<double>& per_band, double sample_rate);

// `c` read on the contract's 80 Hz-10 kHz grid (fine_hz), live mask kept.
FineCurve to_display_grid(const FineCurve& c);

}  // namespace sonora::analyze::guitar_rebuild
