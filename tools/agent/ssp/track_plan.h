// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the track, group, VCA and folder tools (slice T3d) stage: each plan
// reads the staged session and one call's arguments and returns the model
// operations, or the one-line refusal. Pure: no engine, no socket, so the
// rules are tested without a server. The ids a plan introduces start at
// `next_id` (the staged file's highest id plus one); the provider retries
// once when the engine says an id is taken, because the file does not carry
// the live counter.
#pragma once

#include <string>
#include <vector>

#include <sonora/json/json.h>
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::agent::ssp {

struct TrackPlan {
    std::vector<model::Operation> ops;
    std::string refusal;   // set when ops is empty
    bool ok() const { return refusal.empty() && !ops.empty(); }
};

struct PlanInput {
    const model::Snapshot& session;
    const json::Value& args;
    model::Id next_id;
};

// "trk:12" -> 12 and back; false when the prefix or the number is wrong.
bool parse_object_id(const std::string& text, const char* prefix, model::Id& out);
std::string object_id(const char* prefix, model::Id id);

// Tracks (track_plan.cpp).
TrackPlan plan_track_add(const PlanInput& in);
TrackPlan plan_track_reorder(const PlanInput& in);
TrackPlan plan_strip_rename(const PlanInput& in);
TrackPlan plan_strip_colour(const PlanInput& in);

// Groups, VCA masters, folders (structure_plan.cpp).
TrackPlan plan_group_create(const PlanInput& in);
TrackPlan plan_group_set(const PlanInput& in);
TrackPlan plan_vca_create(const PlanInput& in);
TrackPlan plan_vca_set(const PlanInput& in);
TrackPlan plan_folder_create(const PlanInput& in);
TrackPlan plan_folder_set(const PlanInput& in);
TrackPlan plan_folder_move(const PlanInput& in);

}  // namespace sonora::agent::ssp
