// SPDX-License-Identifier: GPL-3.0-or-later
//
// From onsets to offsets (ADR-0353 Decision 1). Each strong onset of a unit
// is matched to the reference's nearest strong onset within the search
// span. The match must be mutual, so one dense passage cannot pair two
// notes with one hit. The deltas are then cut into the fewest stretches of
// one offset: a stretch ends only where the delta really changes (two
// deltas in a row past the change threshold and 3 x the stretch's MAD), and
// lasts at least `min_frames`, which is one beat. A stretch whose offset is
// within the threshold of its neighbour's is merged into it, so a region
// that does not wander is shifted whole and never cut.
#pragma once

#include <cstdint>
#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct Delta {
    double at = 0.0;     // the unit's onset, original timeline
    double delta = 0.0;  // unit onset - reference onset, frames
};

struct OffsetSettings {
    double max_lag = 0.0;    // search span, frames (60 ms)
    double change = 0.0;     // change threshold, frames (1.5 ms)
    double min_frames = 0.0; // shortest stretch, frames (one beat)
    float min_strength = 0.3f;
};

std::vector<Delta> match_onsets(const std::vector<Onset>& unit, const std::vector<Onset>& reference,
                                const OffsetSettings& s);

struct Stretch {
    double start = 0.0;        // original timeline; the first is 0
    std::int64_t offset = 0;   // the shift to apply: -median(delta), rounded
    double confidence = 0.0;
    double first_at = 0.0;     // its first and last matched onset
    double last_at = 0.0;
    std::size_t count = 0;     // matched onsets in it, outliers left out
    double mad = 0.0;
};

// Empty when there is no delta. `strong_onsets` is how many of the unit's
// onsets were strong enough to match, for the confidence's matched share.
std::vector<Stretch> segment_deltas(const std::vector<Delta>& deltas, std::size_t strong_onsets,
                                    const OffsetSettings& s);

// The unit's confidence: the matched share of its strong onsets times the
// mean of its stretches' consistency, weighted by their matches.
double unit_confidence(const std::vector<Stretch>& stretches, std::size_t strong_onsets);

double median_of(std::vector<double> v);

}  // namespace sonora::analyze::synctracks
