// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder's per-track flattening: an audio track's active playlist
// as PlanSegments in timeline order, crossfades applied, muted regions out.
// Control thread only; allocates.
#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/plan_builder.h"

namespace sonora::plan_regions {

// One build's sources: each asked of `slot` once, its answer kept here.
struct SourceLookup {
    explicit SourceLookup(const SourceSlot& s) : slot(s) {}
    const SourceSlot& slot;
    std::unordered_map<model::Id, uint32_t> slot_of;
    std::map<model::Id, MissingRef> missing;   // by id, ascending
};

// `t` is an audio track of 1 or 2 channels; `where` names it in an error.
// A region with a channel whose source is missing gets no segment, and is
// counted in `sources.missing` (ADR-0301). Each region's clip gain line is
// appended to `gain_points`. `declick_frames` as BuildLimits has it.
bool flatten_track(const model::Snapshot& snapshot, const model::TrackEdit& t,
                   const std::string& where, SourceLookup& sources, int64_t declick_frames,
                   std::vector<PlanAutoPoint>& gain_points, std::vector<PlanSegment>& segs,
                   std::string& error);

}  // namespace sonora::plan_regions
