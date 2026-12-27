// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a trim or a move is submitted under Shuffle (ADR-0153): the ripple is
// planned into members, so one track or several can go in one undo step.
#include "edit_controller.h"

#include <algorithm>

#include "edit_controller_detail.h"
#include "edit_shuffle_ops.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

bool EditController::plan_shuffle_trim(const TrimRegion& op, std::vector<Member>& out, int& at,
                                       std::string& why) const {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), op.region, &t);
    if (r == nullptr) {
        why = "the region is gone";
        return false;
    }
    if (r->clip_group != 0) {
        why = "a grouped clip does not ripple in Shuffle mode; ungroup it or use Slip. "
              "Nothing was trimmed.";
        return false;
    }
    TrimRegion limited = op;
    if (!shuffle_limit_trim(*active(t), *r, limited)) return true;
    shuffle_trim(*active(t), *r, limited, out);
    at = track_index(snapshot(), t->id);
    return true;
}

// Every trim is planned before any is submitted, so a track that refuses
// (a grouped clip under Shuffle) leaves all the others untouched, and the
// rest go in as one undo step.
bool EditController::submit_trims(const std::vector<TrimRegion>& ops, std::string& why) {
    const bool shuffle = mode_ == EditMode::Shuffle;
    std::vector<Member> members;
    std::vector<int> at;
    for (const TrimRegion& op : ops) {
        if (!shuffle) {
            members.push_back(op);
            continue;
        }
        int index = -1;
        std::string reason;
        if (!plan_shuffle_trim(op, members, index, reason)) {
            const TrackEdit* t = nullptr;
            find_region(snapshot(), op.region, &t);
            why = (ops.size() > 1 && t != nullptr ? t->name + ": " : std::string()) + reason;
            return false;
        }
        if (index >= 0) at.push_back(index);
    }
    if (members.empty()) return true;
    if (!shuffle) {
        return members.size() == 1 ? submit(to_operation(members.front()), why)
                                   : submit_compound(std::move(members), "Trim", "trimmed", why);
    }
    if (!submit_compound(std::move(members), "Trim", "trimmed", why)) return false;
    note_shuffle_automation("Trim", at);
    return true;
}

bool EditController::plan_shuffle_move(const MoveRegion& op, std::vector<Member>& out,
                                       std::string& why) {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), op.region, &t);
    if (r == nullptr) {
        why = "the region is gone";
        return false;
    }
    if (r->clip_group != 0) {
        why = "a grouped clip does not ripple in Shuffle mode; ungroup it or use Slip. "
              "Nothing was moved.";
        return false;
    }
    if (op.position == r->position) return true;
    shuffle_move(*active(t), *r, op.position, [this]() { return doc_.reserve_id(); }, out);
    return true;
}

bool EditController::submit_shuffle_move(const MoveRegion& op, std::string& why) {
    std::vector<Member> members;
    if (!plan_shuffle_move(op, members, why)) return false;
    if (members.empty()) return true;
    const TrackEdit* t = nullptr;
    find_region(snapshot(), op.region, &t);
    const int at = track_index(snapshot(), t->id);
    if (!submit_compound(std::move(members), "Move", "moved", why)) return false;
    note_shuffle_automation("Move", at, 1);
    return true;
}

bool EditController::submit_trim(const TrimRegion& op, std::string& why) {
    return submit_trims({op}, why);
}

bool EditController::submit_place(const MoveRegion& op, std::string& why) {
    return mode_ == EditMode::Shuffle ? submit_shuffle_move(op, why) : submit_move(op, why);
}

void EditController::note_shuffle_automation(const char* gesture, int first, int count) {
    std::vector<int> tracks;
    for (int i = 0; i < count; ++i) tracks.push_back(first + i);
    note_shuffle_automation(gesture, tracks);
}

void EditController::note_shuffle_automation(const char* gesture, const std::vector<int>& tracks) {
    // Pro Tools' Automation Follows Edit would carry the lanes along with the
    // ripple; ours stay put, and an edit that leaves a lane out of step with
    // its audio says so.
    std::vector<std::string> names;
    for (const int index : tracks) {
        const TrackEdit* t = track(index);
        if (t == nullptr) continue;
        const bool any = std::any_of(t->automation.begin(), t->automation.end(), [](const auto& l) {
            return l != nullptr && !l->points.empty();
        });
        if (any) names.push_back(t->name);
    }
    follow_notice_.clear();
    if (names.empty()) return;
    follow_notice_ = std::string("Automation did not follow the Shuffle ") + gesture + ": " +
                     spoken_list(names) + (names.size() == 1 ? " keeps" : " keep") +
                     " its automation where it was";
}

}  // namespace sonora::ui
