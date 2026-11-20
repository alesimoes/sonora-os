// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder's per-track flattening: an audio track's active playlist
// as PlanSegments in timeline order, crossfades applied, muted regions out.
// Control thread only; allocates.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/plan_builder.h"

namespace sonora::plan_regions {

// `t` is an audio track of 1 or 2 channels; `where` names it in an error.
// Sources are registered through `source_slot` once per build, remembered in
// `slot_of`; each region's clip gain line is appended to `gain_points`.
bool flatten_track(const model::Snapshot& snapshot, const model::TrackEdit& t,
                   const std::string& where, const SourceSlot& source_slot,
                   std::unordered_map<model::Id, uint32_t>& slot_of,
                   std::vector<PlanAutoPoint>& gain_points, std::vector<PlanSegment>& segs,
                   std::string& error);

}  // namespace sonora::plan_regions
