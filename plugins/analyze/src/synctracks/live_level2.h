// SPDX-License-Identifier: GPL-3.0-or-later
//
// The live rule's level 2 (owner, lvl2): more alignment points than the
// kit's beat heads, and a lag that may change over the song.
//
// Subdivisions. Between two beats of the tracked line the eighth (1/2) and
// the sixteenths (1/4, 3/4) are extra targets, but only where the kit really
// plays there (a hat, a ghost snare, a double kick): the target is that hit,
// not the grid point, so a triplet feel or a pushed hat stays the drummer's.
// A grid point takes the strongest kit hit within min(scan, 0.45 of the
// sixteenth) that is not a beat head.
//
// Matching. Every target, head or subdivision, looks for the unit's
// strongest own onset within w = min(scan, 0.45 of the distance to the
// neighbouring target) of target + local lag. Heads go first and own the
// onset they take (a beat head beats a subdivision). A note within 20 % of
// the interval of the midpoint between its target and the neighbouring one
// (|d - spacing/2| <= 0.2 spacing) is ambiguous and not moved; neither is a
// note in the window's outer 10 %. Beat coverage (the confidence, unchanged)
// and subdivision coverage are counted apart.
//
// Local lag. Besides the constant lag (simple_sync.h), the lag of the unit's
// strong onsets against the kit's heads in sliding windows of 4 bars, hop 2
// bars: the peak of the 2 ms histogram of onset - head within +-reach, its
// confidence the share of the window's heads (or onsets, the fewer) within
// one bin of the peak. Confident windows (>= 4 heads, share >= 0.25) are
// interpolated at their centres; elsewhere the constant lag stands. The
// local lag is the centre of each target's window: the rhythm guitars had
// half their played beats with no note within +-80 ms of the head (49 %,
// bass 29 %, measured on the owner's session), a lag drifting over the song.
#pragma once

#include <cstddef>
#include <vector>

#include "synctracks/matching.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

constexpr double kAmbiguousShare = 0.2;
constexpr double kLagWindowBars = 4.0, kLagHopBars = 2.0;
constexpr double kLagConfident = 0.25;
constexpr std::size_t kLagMinHeads = 4;

// Kit hits at the eighth and sixteenth positions, marked `sub`, time ordered.
std::vector<Target> subdivision_targets(const std::vector<Target>& kit_hits, const std::vector<Target>& heads,
                                        const std::vector<double>& beats, double scan, double rate);

// Heads and subdivisions in one time-ordered list.
std::vector<Target> merge_targets(const std::vector<Target>& heads, const std::vector<Target>& subs);

struct LagCurve {
    std::vector<double> at;    // window centres, frames (confident windows only)
    std::vector<double> lag;   // frames, onset - head
    std::size_t windows = 0;   // every window looked at
    double lag_at(double t, double fallback) const;
};

LagCurve local_lag_curve(const std::vector<Onset>& own, const std::vector<Target>& heads, const std::vector<double>& beats,
                         int beats_per_bar, double reach, double rate);

struct Level2Counts {
    std::size_t active = 0, beyond = 0, silent = 0, edge = 0, matched = 0;  // beat heads, as before
    std::size_t sub_active = 0, sub_matched = 0;                            // subdivisions
    std::size_t ambiguous = 0;
};

// Matches over `targets` (heads and subdivisions); returns the beat
// coverage, matched heads over active heads.
double level2_matches(const std::vector<Onset>& on, const std::vector<Target>& targets, double scan, double beat,
                      const LagCurve& curve, double lag, std::vector<Match>& m, Level2Counts& c);

}  // namespace sonora::analyze::synctracks
