// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two edits on the selected range: Trim to Selection keeps what lies inside
// it, Insert Silence empties it (Slip, Spot and Grid) or opens it (Shuffle).
// One Compound each, on every selected track.
#include <algorithm>

#include "automation_edit.h"
#include "edit_clipboard.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

bool EditController::trim_to_selection(std::string& why) {
    if (autolane_selected()) {
        why = "Trim to Selection trims clips, not an automation lane; drag the range on the "
              "track. Nothing was trimmed.";
        return false;
    }
    if (sel_.region != kNoId || !sel_.has_range()) {
        why = "drag a time range inside the clips first: what lies outside it is trimmed away. "
              "Nothing was trimmed.";
        return false;
    }
    if (mode_ == EditMode::Shuffle) {
        // The first end's ripple would move the clip from under the range.
        why = "Trim to Selection works in Slip, Spot and Grid; in Shuffle trim one end at a "
              "time. Nothing was trimmed.";
        return false;
    }
    std::vector<Member> members;
    std::vector<std::string> midi;
    const std::vector<int> rows = selected_tracks();
    for (const int i : rows) {
        const Playlist* p = active(track(i));
        if (p == nullptr) {
            midi.push_back(track(i)->name);
            continue;
        }
        const std::size_t mark = members.size();
        for (const Region& r : p->regions) {
            if (r.position >= sel_.end || r.end() <= sel_.start) continue;
            if (r.end() > sel_.end) members.push_back(TrimRegion{p->id, r.id, Edge::End, sel_.end});
            if (r.position < sel_.start) {
                members.push_back(TrimRegion{p->id, r.id, Edge::Start, sel_.start});
            }
        }
        if (members.size() != mark && refuses_frozen(i, "trimmed", why)) return false;
    }
    if (members.empty()) {
        why = "no clip in the selection reaches outside it, so there is nothing to trim";
        return false;
    }
    if (!submit_compound(std::move(members), "Trim to Selection", "trimmed", why)) return false;
    follow_notice_.clear();
    append_midi_note(follow_notice_, midi, "Trim to Selection");
    return true;
}

bool EditController::insert_silence(std::string& why) {
    const char* gesture = "Insert Silence";
    if (autolane_selected()) {
        why = "Insert Silence acts on clips, not on an automation lane; drag the range on the "
              "track. Nothing was silenced.";
        return false;
    }
    if (picks_apart()) return delete_picks(gesture, "silenced", why);
    Span e;
    if (!edit_range(e, "silenced", why)) return false;
    const bool shuffle = mode_ == EditMode::Shuffle;
    const auto next = [this]() { return doc_.reserve_id(); };
    std::vector<Member> members;
    std::vector<std::string> midi, left_names;
    const std::vector<int> rows = span_tracks(e);
    for (const int i : rows) {
        const Playlist* p = active(track(i));
        if (p == nullptr) {
            midi.push_back(track(i)->name);
            continue;
        }
        const std::size_t mark = members.size();
        if (shuffle) shuffle_open(*p, e.a, e.b - e.a, next, members);
        else clear_range(*p, e.a, e.b, next, members);
        if (members.size() != mark && refuses_frozen(i, "silenced", why)) return false;
    }
    if (members.empty()) {
        why = shuffle ? "there is no clip at or after the range to move; nothing was inserted"
                      : "there is no clip in the selection; it is silent already";
        return false;
    }
    if (automation_follows_edit_ && !shuffle) follow_clears(rows, e.a, e.b, members, left_names);
    if (!submit_compound(std::move(members), gesture, "silenced", why)) return false;
    if (shuffle) note_shuffle_automation(gesture, rows);
    else note_left_behind(gesture, left_names);
    append_midi_note(follow_notice_, midi, gesture);
    reselect(e, e.a, e.b);
    return true;
}

// The lanes of `rows` emptied over [a, b) with the clips, appended after the
// clips' own members, which reserve ids in order; a lane edit reserves none.
void EditController::follow_clears(const std::vector<int>& rows, Frames a, Frames b,
                                   std::vector<Member>& members,
                                   std::vector<std::string>& left_names) const {
    for (const int i : rows) {
        if (active(track(i)) == nullptr) continue;   // its clips stay
        std::vector<const AutomationLane*> left;
        for (EditAutomation& f : follow_clear_ops(*track(i), a, b, &left)) {
            members.push_back(std::move(f));
        }
        for (std::string& n : lane_labels(*track(i), left)) left_names.push_back(std::move(n));
    }
}

// The lanes with a point under what Copy or Duplicate is about to take: the
// clipboard holds clips only, and what it leaves is said, never silent.
std::vector<std::string> EditController::lanes_under_selection() const {
    std::vector<std::string> out;
    if (!automation_follows_edit_) return out;
    const auto look = [&out](const TrackEdit& t, Frames a, Frames b) {
        std::vector<const AutomationLane*> lanes;
        for (const auto& lane : t.automation) {
            if (lane == nullptr || lane->points.empty()) continue;
            // One value all along: there is nothing a copy would lose.
            const float level = lane->points.front().value;
            if (std::all_of(lane->points.begin(), lane->points.end(),
                            [level](const AutomationPoint& p) { return p.value == level; })) {
                continue;
            }
            for (const AutomationPoint& p : lane->points) {
                if (p.at < a || p.at > b) continue;
                lanes.push_back(lane.get());
                break;
            }
        }
        for (std::string& n : lane_labels(t, lanes)) {
            if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(std::move(n));
        }
    };
    if (many_picked()) {
        for (const Id id : live_picks(sel_)) {
            const TrackEdit* t = nullptr;
            const Region* r = find_region(snapshot(), id, &t);
            look(*t, r->position, r->end());
        }
        return out;
    }
    Span e;
    std::string ignored;
    if (!edit_range(e, "", ignored)) return out;
    for (const int i : span_tracks(e)) look(*track(i), e.a, e.b);
    return out;
}

void EditController::note_not_carried(const char* gesture, const std::vector<std::string>& lanes) {
    if (lanes.empty()) return;
    follow_notice_ += std::string(follow_notice_.empty() ? "" : ". ") + gesture +
                      " placed the clips without their automation (" + spoken_list(lanes) +
                      "); to bring it, select the range on the lane and copy it there";
}

}  // namespace sonora::ui
