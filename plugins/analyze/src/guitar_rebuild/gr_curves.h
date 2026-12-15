// SPDX-License-Identifier: GPL-3.0-or-later
//
// Between the three grids Guitar Rebuild lives on (ADR-0379 §5): the fine bands
// (1/96 octave, 80 Hz-10 kHz), the spectral match's FFT bins (0.37 Hz) and the
// contract's RebuildCurve. Offline only; allocates.
#pragma once

#include <vector>

#include "gr_fine.h"
#include "sonora/spectral_match/gain_curve.h"

namespace sonora::analyze::guitar_rebuild {

// The contract's curve for a fine curve: same grid, every point clamped to
// +/-kMaxRebuildCurveDb (a band with no signal reads -60, not -100).
api::RebuildCurve to_api_curve(const FineCurve& c);

// target minus current per fine band, 0 where the target says "leave it",
// brought in smoothly over 90-130 Hz.
std::vector<double> fine_deviation(const FineCurve& target, const FineCurve& current);

// Per FFT bin by linear interpolation along log frequency; 0 outside the grid.
std::vector<double> bins_from_fine(const std::vector<double>& per_band, double sample_rate);

// Mean gain of the bins inside each fine band (the nearest bins when narrower).
std::vector<double> fine_from_bins(const std::vector<float>& gain_db, double sample_rate);

}  // namespace sonora::analyze::guitar_rebuild
