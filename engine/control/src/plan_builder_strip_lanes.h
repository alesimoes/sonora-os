// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder's strip and send lanes (ADR-0027 §10): an aux return's
// Volume, Pan and Mute, the Master's Volume and every send's level and pan,
// counted before the plan is allocated and copied into its one allocation
// after. Control thread only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/plan_builder.h"
#include "sonora/playback_plan.h"

namespace sonora::plan_lanes {

struct StripLane {
    bool send = false;
    uint32_t strip = 0;   // engine strip: bus b, or the Master at max_buses
    uint32_t param = 0;   // PlanStripParam, or PlanSendParam for a send
    uint32_t slot = 0;    // sends only
    const model::AutomationLane* lane = nullptr;
};

struct StripLanes {
    std::size_t points = 0;
    std::size_t send_lanes = 0;
    std::vector<StripLane> lanes;
};

// The plan's strip table: one per bus the engine can hold, and the Master.
inline uint32_t plan_strips(const BuildLimits& limits) { return limits.max_buses + 1; }

// Counts the lanes. False, with `error`, when the sends' lanes pass what
// (engine_tracks + max_buses) x kStripSendSlots x 2 allows.
bool count_strip_lanes(const model::Snapshot& snapshot, const BuildLimits& limits,
                       StripLanes& out, std::string& error);

// Fills every PlanStrip's key and lanes and the send lanes from auto_points
// index `at`, which it advances.
void copy_strip_lanes(const model::Snapshot& snapshot, const BuildLimits& limits,
                      const StripLanes& found, PlaybackPlan& plan, uint32_t& at);

}  // namespace sonora::plan_lanes
