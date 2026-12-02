// SPDX-License-Identifier: GPL-3.0-or-later
//
// The live-band rule's two stages (owner, 2026-12-02): one constant lag per
// unit, the peak of its head deltas, then pieces of at least 0.75 beat
// whose shifts differ by more than the tolerance.
#pragma once

#include <cstddef>
#include <vector>

#include "synctracks/fit.h"
#include "synctracks/matching.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct LagPeak {
    double lag = 0.0;    // frames, onset - head: positive, the unit is late
    double share = 0.0;  // heads with a strong onset within +-10 ms of it over heads with one within reach
};

// The histogram of strong onset - head over +-reach (2 ms bins, [1 2 1]
// smoothed); its peak.
LagPeak constant_lag(const std::vector<Onset>& own, const std::vector<Target>& heads, double reach, double rate);

// Pieces over time-ordered matches: a new piece where the 9-match running
// median of the delta moves more than twice `tol` from the piece's level
// and the piece is at least `min_len` long; then neighbours closer than
// `tol` merge. Each shift is the piece's median -delta.
std::vector<Piece> simple_pieces(const std::vector<Match>& m, double tol, double min_len);

}  // namespace sonora::analyze::synctracks
