// SPDX-License-Identifier: GPL-3.0-or-later
//
// How an edit reaches the document: as one Compound, with the automation
// that follows it, and a clip group moved whole.
#include <string>
#include <utility>
#include <vector>

#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

bool EditController::submit_compound(std::vector<Member> members, const char* gesture,
                                     const char* nothing_was, std::string& why) {
    const std::string too_many = over_limit(gesture, nothing_was, members.size());
    if (!too_many.empty()) {
        why = too_many;
        return false;
    }
    return submit(Compound{std::move(members), gesture}, why);
}

bool EditController::submit_following(Member op, std::vector<EditAutomation> follow,
                                      const char* gesture, const char* nothing_was,
                                      std::string& why) {
    if (follow.empty()) return submit(to_operation(op), why);
    std::vector<Member> members{std::move(op)};
    for (EditAutomation& f : follow) members.push_back(std::move(f));
    return submit_compound(std::move(members), gesture, nothing_was, why);
}

bool EditController::submit_move(const MoveRegion& op, std::string& why) {
    // A clip in a group takes its group along (ADR-0052), and with Automation
    // Follows Edit each member's lane span goes too, in the same Compound so
    // one undo reverts clips and lanes together (ADR-0098 follow-up c).
    std::vector<Member> group;
    if (group_move_ops(op, group)) {
        std::vector<std::string> left_all;
        const TrackEdit* t = nullptr;
        if (automation_follows_edit_ && find_region(snapshot(), op.region, &t) != nullptr) {
            // One track's members, so one edit a lane for all of them.
            std::vector<LaneMove> rides;
            for (const Member& m : group) {
                const MoveRegion* step = get_if<MoveRegion>(&m);
                const Region* r = step ? find_region(snapshot(), step->region) : nullptr;
                if (r != nullptr) rides.push_back({r->position, r->end(), step->position});
            }
            std::vector<const AutomationLane*> left;
            for (EditAutomation& f : follow_moves_ops(*t, std::move(rides), &left)) {
                group.push_back(std::move(f));
            }
            left_all = lane_labels(*t, left);
        }
        if (!submit_compound(std::move(group), "Move Group", "moved", why)) return false;
        note_left_behind("Move", left_all);
        return true;
    }
    std::vector<EditAutomation> follow;
    std::vector<std::string> left_names;
    const TrackEdit* t = nullptr;
    const Region* r = automation_follows_edit_ ? find_region(snapshot(), op.region, &t) : nullptr;
    if (r != nullptr) {
        std::vector<const AutomationLane*> left;
        follow = follow_move_ops(*t, r->position, r->end(), op.position, &left);
        left_names = lane_labels(*t, left);
    }
    if (!submit_following(op, std::move(follow), "Move", "moved", why)) return false;
    note_left_behind("Move", left_names);
    return true;
}

void EditController::note_left_behind(const char* gesture, const std::vector<std::string>& lanes) {
    follow_notice_.clear();
    if (lanes.empty()) return;
    std::string names;
    for (const std::string& n : lanes) names += (names.empty() ? "" : ", ") + n;
    const bool one = lanes.size() == 1;
    follow_notice_ = std::string("Automation did not follow the ") + gesture + ": " + names +
                     (one ? " holds " : " hold ") + std::to_string(kMaxAutomationPoints) +
                     " points, the most a lane holds, and " + (one ? "stays" : "stay") +
                     " as it was";
}

}  // namespace sonora::ui
