// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2, windows of constant tempo and the continuous grid (design 18.3):
// the exact dynamic programme over bar lines with Huber's loss at 2.5 s and
// the price gamma = 4 s^2 ln M per extra window, a second cut at a quarter
// of that price inside ramps only, their end windows kept as plateaus
// (ADR-0353 "Window price", revision 1), then one continuous
// piecewise-linear fit with knots at the window bounds.
#pragma once

#include <vector>

#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks::phase2 {

// The knots (beat indices) the windows start at, plus the last beat:
// knots.front() == 0, knots.back() == beats.size() - 1. `is_break[j]` marks
// window j (between knots j and j+1) as a forced break (no backbone).
struct WindowCut {
    std::vector<int> knots;
    std::vector<bool> is_break;
};

WindowCut cut_windows(const std::vector<BeatEvidence>& beats, int beats_per_bar, double scatter);

// The grid through the beats with those knots (Huber IRLS, tridiagonal);
// beats before the first knot or after the last do not enter.
DrumGrid fit_grid(const std::vector<BeatEvidence>& beats, const WindowCut& cut, double scatter);

// Windows from the grid: bpm, bounds, backbone hits and confidence
// (min(1, beats with evidence / 8) * R, R the concentration of the beat
// evidence on g's sixteenth circle).
std::vector<TempoWindow> describe_windows(const DrumGrid& grid, const WindowCut& cut, const std::vector<BeatEvidence>& beats,
                                          const std::vector<DrumHit>& hits, double rate, int beats_per_bar);

// Exposed for the tests: the Huber cost of the best line through beats [k0, k1).
double window_cost(const std::vector<BeatEvidence>& beats, int k0, int k1, double huber_c, double mean_weight);

}  // namespace sonora::analyze::synctracks::phase2
