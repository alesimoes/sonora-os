// SPDX-License-Identifier: GPL-3.0-or-later
//
// The acoustic-copy rule (design: brain/research/sync-tracks-algorithm.md
// 4.2c, rule 2). Bleed of the reference is the same acoustic event as the
// reference's onset: it sits at one fixed delay with only the detector's
// scatter, so it shows as a spike in the histogram of the unit's matched
// deltas, which a played part cannot make. A spike under 80 % of the matches
// is foreign when it is quieter or interleaved; one of 80 % or more triggers
// a second pick without it, which tells a hidden part (S21b) from a locked
// one (S21d). v1 tests copies of the reference only. Offline; allocates.
#pragma once

#include <cstddef>
#include <vector>

#include "synctracks/joins.h"
#include "synctracks/matching.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct Spike {
    bool found = false;
    double d_c = 0.0;                  // frames
    std::size_t n_c = 0;               // distinct beats with a match within +-0.5 ms of d_c
    double rate = 0.0;                 // matches per ms within 10.5 ms of it, outside +-0.5
    double lambda = 0.0;               // the null rate per 1 ms window
    double q = 1.0;                    // P(Poisson(lambda) >= n_c)
    int windows = 0;                   // W, the steps searched
    std::vector<std::size_t> members;  // match indices within +-0.5 ms of d_c
    std::vector<double> deltas;        // the first matching's deltas, frames (printed by S21)
    bool nearly_all = false;           // n_c >= 80 % of the matches
    bool quieter = false;              // median A of the spike <= 0.5 * median A of the rest
    std::size_t runs = 0;              // separate runs of the spike's onsets in time order
    bool second_pick = false;          // the second pick ran
    std::vector<double> second_deltas; // its matches' deltas, frames
    double second_amp = 0.0;           // median A of its matches over the spike's
    bool foreign = false;              // the spike's onsets were marked foreign
    std::vector<double> copies;        // their peaks (kit_return.h reads them)
};

constexpr double kSpikeAlpha = 0.001;

// P(Poisson(lambda) >= k), stable for small lambda (the upper series).
double poisson_tail(int k, double lambda);

// The spike statistic over one matching (4.2c, 8507ece2d): n(d) = distinct
// beats (of `beats`; each match its own when empty) with a match within
// +-0.5 ms of d; d_c its argmax in 0.25 ms steps over +-12 ms (W steps);
// lambda = max(rate, matches / (2 * max_lag in ms)); a spike when
// P(Poisson(lambda) >= n_c) <= 0.001 / W. Fills `quieter` and `runs` from
// `own[m.onset].amp`.
Spike find_spike(const std::vector<Match>& m, const std::vector<Onset>& own, const std::vector<double>& beats, double rate,
                 double max_lag);

// What one set of onsets gives against the targets: its own onsets, the
// coarse lag and the matches.
struct Matched {
    std::vector<Onset> all;  // every onset, foreign marked
    std::vector<Onset> own;
    CoarseLag lag;
    std::vector<Match> m;
};

struct CopySettings {
    double rate = 48000.0;
    double max_lag = 0.0;         // frames
    double foreign_window = 0.0;  // A_top's half-width, frames
    double scan = 0.0;            // per-note scan half-width (6.8), frames
};

// Applies rule 2 to a first matching `x`, which it may replace: the spike's
// onsets marked foreign and the unit matched again, or the second pick's
// onsets taking over. Returns the spike as found and decided.
Spike resolve_copies(const Members& audio, const std::vector<Target>& targets, const BeatGrid& grid,
                     const CopySettings& s, Matched& x);

}  // namespace sonora::analyze::synctracks
