// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fit (design 6.6, M1): a piecewise-constant shift with a price per
// change, solved exactly by dynamic programming (a Potts functional;
// Friedrich et al. 2008). Smoothing that keeps edges: a moving average or a
// spline would bend shifts across attacks, which cut-and-slide cannot
// realise.
//
// Cut candidates are strong onsets with room for a join, so the shift only
// ever changes just before an attack, never inside a held note. A piece
// costs the weighted squared spread of the shifts its matched notes want;
// a cut costs gamma = 0.5 * w_typ * tolerance^2, cheaper on a beat and
// dearer before a soft onset. With that price a step between two one-note
// pieces is cut exactly when the wanted shifts differ by more than the
// tolerance; more notes on each side let smaller steps through. The
// boundaries come from the squared cost, each piece's shift from the
// weighted median (robust), rounded once to a whole frame.
//
// This replaces the first analysis's running median, which dropped most
// notes of a part with 10 ms of note-to-note scatter as outliers and left
// it alone (6.1; test S6).
#pragma once

#include <cstdint>
#include <vector>

#include "synctracks/matching.h"
#include "synctracks/onsets.h"
#include "synctracks/tempo.h"

namespace sonora::analyze::synctracks {

struct FitSettings {
    double rate = 48000.0;
    double tolerance = 0.0;  // frames; the effective one is at least 1.5 ms
    double max_lag = 0.0;    // frames
    // v1 (design 6.8): a piece's shift stays within +-scan of the
    // whole-unit shift `center` (= -l0), and within +-max_lag overall.
    double scan = 0.0;       // frames; 0: no scan clamp
    double center = 0.0;     // frames, shift units
    double min_piece = 0.0;  // L_min, frames
    double strength = 1.0;   // applied to each piece after the fit (6.4): d_k = round(strength * D_k)
};

double effective_tolerance(const FitSettings& s);

struct Piece {
    std::size_t onset = SIZE_MAX;  // the onset that starts it; SIZE_MAX: the span's start
    double start = 0.0;            // that onset's peak (0 for the first piece)
    std::size_t m_lo = 0, m_hi = 0;  // its matches, [m_lo, m_hi) of the time-ordered list
    double want = 0.0;             // weighted median of the wanted shifts, frames
    std::int64_t shift = 0;        // d_k
    double weight = 0.0;           // W, matched weight
    double resid = 0.0;            // weighted median |u_i - d_k|, frames
    double conf = 0.0;             // C_piece (section 10)
};

double typical_weight(const std::vector<Match>& m);

std::vector<Piece> fit_pieces(const std::vector<Onset>& onsets, const std::vector<Match>& matches, const BeatGrid& grid,
                              const FitSettings& s);

// Joins piece i and i + 1 into one; its shift is the weighted median of the
// union, rounded and clamped; then the clean-up runs again.
void merge_pieces(std::vector<Piece>& p, std::size_t i, const std::vector<Match>& m, const FitSettings& s);

// The shift a note at `at` gets from the pieces.
std::int64_t shift_at(const std::vector<Piece>& p, double at);

}  // namespace sonora::analyze::synctracks
