// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note map as the automation lane of AS Root's `note` (ADR-0413 section 2),
// and whether an insert can play one.
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"
#include "sonora/ui_root_notes/root_map.h"

namespace sonora::ui_root_notes {

inline constexpr const char* kNoteKey = "note";

bool is_root_plugin(const model::PluginRef& plugin);

// Steps in Hz, 0 between the notes; muted notes are left out.
std::vector<model::AutomationPoint> lane_points(const RootMap& map);
// The notes a lane plays: its level stretches at a pitch the plug-in raises.
std::vector<MapNote> lane_notes(const std::vector<model::AutomationPoint>& points);

struct RootSlot {
    enum class Problem { None, NoInsert, NotATrack, NotLv2 };
    Problem problem = Problem::NoInsert;
    model::Id track = 0, insert = 0;
    std::vector<model::AutomationPoint> points;   // the lane now; empty: no map
    bool automation_plays = true;                 // the track reads its automation
};
// `track`: the id of the strip the insert is on.
RootSlot read_slot(const model::Snapshot& session, model::Id track, model::Id insert);
// What to tell the user, "" for None.
const char* problem_text(RootSlot::Problem p);

// The whole lane replaced by the map: one undo step. False with `why` for a
// map with more steps than a lane holds.
bool make_lane_edit(const RootSlot& slot, const RootMap& map, model::EditAutomation& out, std::string& why);

}  // namespace sonora::ui_root_notes
