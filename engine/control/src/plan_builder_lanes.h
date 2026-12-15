// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder's lane pass (ADR-0027 §2, §5): which of a track's lanes
// the plan carries, counted before the plan is allocated and copied into
// its one allocation after, so the audio thread only reads them. Control
// thread only; kept out of plan_builder.cpp, which was past the size the
// code-structure rule allows.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/plan_builder.h"
#include "sonora/plan_graph.h"
#include "sonora/playback_plan.h"

namespace sonora::plan_lanes {

using Tracks = std::vector<std::shared_ptr<const model::TrackEdit>>;

struct PluginLane {
    LaneTarget target;
    const model::AutomationLane* lane = nullptr;
};

// What the count pass found: the points the track lanes and the plugin
// lanes take in PlaybackPlan::auto_points, and the plugin lanes grouped by
// engine track in display order, as the chain nodes are laid out.
struct TrackLanes {
    std::size_t points = 0;
    std::vector<PluginLane> plugin;
    std::vector<uint32_t> first;   // per engine track, into `plugin`
    std::vector<uint32_t> count;
};

// A mute lane the audio thread may play: every value 0 or 1.
bool mute_lane_plays(const model::AutomationLane& l);
// A lane with points, every value finite.
bool finite_lane(const model::AutomationLane& l);

// Counts every track's lanes. False, with `error`, past
// limits.max_plugin_lanes.
bool count_track_lanes(const Tracks& tracks, const std::vector<ChainBinding>& bindings,
                       const LaneResolver& lanes, const BuildLimits& limits, TrackLanes& out,
                       std::string& error);

// Copies the lanes count_track_lanes() found into `plan` from auto_points
// index `at`, which it advances.
void copy_track_lanes(const Tracks& tracks, const TrackLanes& found, PlaybackPlan& plan,
                      uint32_t& at);

// Names each track chain node's plugin lanes, after the layout.
void bind_plugin_lanes(PlaybackPlan& plan, const TrackLanes& found, uint32_t engine_tracks);

}  // namespace sonora::plan_lanes
