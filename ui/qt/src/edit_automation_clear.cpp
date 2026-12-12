// SPDX-License-Identifier: GPL-3.0-or-later
//
// Clearing a whole automation lane (ADR-0372): the lane header's Clear button
// and Clear All Automation on Track. The op is built by clear_lane_op; here
// the track and lane are found, a lane the engine is writing is refused, and
// the ops go in as one undo step.
#include "automation_edit.h"
#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

namespace {

// The modes whose engine writer feeds a lane while the transport rolls.
bool writes_lanes(AutomationMode m) {
    return m == AutomationMode::Touch || m == AutomationMode::Latch ||
           m == AutomationMode::Write || m == AutomationMode::Trim ||
           m == AutomationMode::WriteTrim;
}

}  // namespace

bool EditController::lane_has_points(int index, int lane) const {
    const TrackEdit* t = track(index);
    if (t == nullptr || lane < 0 || lane >= kLaneCount) return false;
    const AutomationLane* l = t->lane(lane_param(lane));
    return l != nullptr && !l->points.empty();
}

namespace {

// The refusal for a writing mode while rolling, empty when the clear may go.
std::string refusal_while_writing(const Snapshot& s, const TrackEdit& t, bool rolling) {
    if (!rolling) return {};
    const TrackMix* m = s.mix.find(t.id);
    if (m == nullptr || !writes_lanes(m->automation)) return {};
    return "stop the transport before clearing a lane that is being written";
}

}  // namespace

bool EditController::clear_automation_lane(int index, int lane, bool rolling, std::string& why) {
    const TrackEdit* t = track(index);
    if (t == nullptr || lane < 0 || lane >= kLaneCount) {
        why = "that lane is gone; nothing was cleared";
        return false;
    }
    const AutomationParam p = lane_param(lane);
    why = refusal_while_writing(snapshot(), *t, rolling);
    if (!why.empty()) return false;
    const AutomationLane* l = t->lane(p);
    EditAutomation op;
    if (l == nullptr || !clear_lane_op(t->id, *l, op)) {
        why = std::string("there is no automation on ") + t->name + "'s " + lane_name(p) +
              " lane; nothing was cleared";
        return false;
    }
    if (!submit(op, why)) return false;
    why = std::string("Cleared ") + lane_name(p) + " on " + t->name + "; Undo brings it back";
    return true;
}

bool EditController::clear_automation_track(int index, bool rolling, std::string& why) {
    const TrackEdit* t = track(index);
    if (t == nullptr) {
        why = "select a track first; nothing was cleared";
        return false;
    }
    why = refusal_while_writing(snapshot(), *t, rolling);
    if (!why.empty()) return false;
    std::vector<EditAutomation> ops;
    for (int lane = 0; lane < kLaneCount; ++lane) {
        const AutomationLane* l = t->lane(lane_param(lane));
        EditAutomation op;
        if (l != nullptr && clear_lane_op(t->id, *l, op)) ops.push_back(std::move(op));
    }
    if (ops.empty()) {
        why = "there is no automation on " + t->name + "; nothing was cleared";
        return false;
    }
    if (!submit_lane_ops(std::move(ops), "Clear Automation", "cleared", why)) return false;
    why = "Cleared all automation on " + t->name + "; Undo brings it back";
    return true;
}

}  // namespace sonora::ui
