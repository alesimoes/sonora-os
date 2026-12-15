// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the spectral match could not give, told to the owner (2026-12-15): the
// lines whose wanted gain lies past the filter's -24..+12 dB, grouped into
// runs with the largest gain asked, and the runs left flat because the source
// or the reference has no signal there. The sidecar lists every line
// (gr_render_files.cpp); the proposal carries these runs as notes, so the wire
// format is unchanged. Offline only; allocates.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/spectral_match/match_loop.h"

namespace sonora::analyze::guitar_rebuild {

using HzRuns = std::vector<std::pair<double, double>>;

// The union of two lists of [low_hz, high_hz] runs, sorted, overlaps joined.
HzRuns merge_runs(const HzRuns& a, const HzRuns& b);

struct CappedRun {
    double low_hz = 0.0, high_hz = 0.0;
    std::size_t lines = 0;
    double worst_hz = 0.0;        // the line asking furthest past its limit
    double requested_db = 0.0;    // what it asked
    double achieved_db = 0.0;     // what it got
};

// Capped lines closer than 1/48 octave join one run; sorted by how far past
// the limit the worst line asks, the largest first.
std::vector<CappedRun> capped_runs(const std::vector<spectral_match::CappedLine>& lines);

// Appends at most four capped-run notes, one "and N more" note and one floor
// note, never past api::kMaxRebuildNotes, each within api::kMaxRebuildText.
void add_limit_notes(const std::vector<spectral_match::CappedLine>& capped, const HzRuns& floor, std::vector<std::string>& notes);

}  // namespace sonora::analyze::guitar_rebuild
