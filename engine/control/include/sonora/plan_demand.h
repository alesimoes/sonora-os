// SPDX-License-Identifier: GPL-3.0-or-later
//
// The peak of a plan's chunk demand (PlaybackPlan::peak_chunk_demand): the
// most reader chunks a window of `window` frames needs at once, over every
// track. Control thread only; allocates.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/playback_plan.h"

namespace sonora {

// Chunks a window starting at `p` needs, summed over every track: per
// segment overlapping it, channels x (ceil(overlap / chunk) + 1). Along a
// track neither starts nor ends decrease (flatten_track refuses the rest).
uint64_t chunk_demand_at(const std::vector<std::vector<PlanSegment>>& tracks, int64_t p,
                         int64_t window, uint32_t chunk);

// The largest chunk_demand_at() over the window positions where a window
// edge meets a segment edge (and position 0), which is where the sum can
// change. One pass over those positions in order, each track followed by
// cursors: the cost is positions x tracks, where asking chunk_demand_at()
// of each was positions x tracks x (a search + the segments in a window),
// 1.1 s for 100 tracks of 200 regions on every edit that builds a plan.
uint64_t peak_chunk_demand(const std::vector<std::vector<PlanSegment>>& tracks, int64_t window,
                           uint32_t chunk);

}  // namespace sonora
