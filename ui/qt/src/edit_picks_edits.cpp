// SPDX-License-Identifier: GPL-3.0-or-later
//
// Cut, Copy, Clear, Duplicate and Nudge on several picked clips
// (edit_picks.cpp): each keeps their places and tracks, and is one undo step.
// What lies between them is not part of the edit.
#include <algorithm>
#include <map>

#include "edit_clipboard.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

// The picked clips, whole with their groups and loops, by display row.
std::map<int, std::vector<const Region*>> by_row(const Snapshot& s, const std::vector<Id>& picks) {
    std::map<int, std::vector<const Region*>> out;
    std::vector<Id> seen;
    for (const Id id : picks) {
        for (const Id member : unit_of(s, id)) {
            if (std::find(seen.begin(), seen.end(), member) != seen.end()) continue;
            seen.push_back(member);
            const TrackEdit* t = nullptr;
            const Region* r = find_region(s, member, &t);
            if (r != nullptr) out[track_index(s, t->id)].push_back(r);
        }
    }
    return out;
}

}  // namespace

bool EditController::shuffle_refuses_picks(const char* nothing_was, std::string& why) const {
    if (mode_ != EditMode::Shuffle) return false;
    why = std::string("several picked clips are edited in Slip, Spot and Grid; Shuffle would have "
                      "to ripple each gap separately. Nothing was ") + nothing_was + ".";
    return true;
}

bool EditController::refuses_frozen(int row, const char* nothing_was, std::string& why) const {
    const Playlist* p = active(track(row));   // none on MIDI and Instrument tracks
    if (p == nullptr || !p->freeze) return false;
    why = track(row)->name + " is frozen; unfreeze it first. Nothing was " + nothing_was + ".";
    return true;
}

bool EditController::copy_picks(Clipboard& out, const char* nothing_was, std::string& why,
                                bool whole_group) const {
    const auto rows = by_row(snapshot(), live_picks(sel_));
    if (rows.empty()) {
        why = std::string("the picked clips are gone; nothing was ") + nothing_was;
        return false;
    }
    Frames a = kMaxInteger, b = 0;
    std::vector<Id> ids;
    for (const auto& [row, regions] : rows) {
        for (const Region* r : regions) {
            a = std::min(a, r->position);
            b = std::max(b, r->end());
            ids.push_back(r->id);
        }
    }
    const auto picked = [&ids](Id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    // An Edit group's clips keep a lane for every member, the ones with no
    // such clip included: a paste on the group starts at its top track.
    int top = rows.begin()->first, bottom = rows.rbegin()->first;
    if (whole_group && linked_only()) {
        const std::vector<int> members = linked_rows({sel_.track});
        top = std::min(top, members.front());
        bottom = std::max(bottom, members.back());
    }
    Clipboard clip;
    clip.sparse = true;
    for (int row = top; row <= bottom; ++row) {
        Clip lane;
        copy_range(snapshot(), *track(row), a, b, lane);
        keep_only(lane, picked);
        clip.lanes.push_back(std::move(lane));
    }
    out = std::move(clip);
    return true;
}

bool EditController::delete_picks(const char* gesture, const char* nothing_was, std::string& why) {
    if (shuffle_refuses_picks(nothing_was, why)) return false;
    const auto rows = by_row(snapshot(), live_picks(sel_));
    std::vector<Member> members;
    std::vector<std::string> left_all;
    Frames earliest = kMaxInteger;
    for (const auto& [row, regions] : rows) {
        if (refuses_frozen(row, nothing_was, why)) return false;
        const TrackEdit& t = *track(row);
        std::vector<FrameSpan> spans;
        for (const Region* r : regions) {
            members.push_back(RemoveRegion{active(&t)->id, r->id});
            spans.push_back({r->position, r->end()});
            earliest = std::min(earliest, r->position);
        }
        if (!automation_follows_edit_) continue;
        for (const FrameSpan& s : merged_spans(std::move(spans))) {
            std::vector<const AutomationLane*> left;
            for (EditAutomation& f : follow_clear_ops(t, s.a, s.b, &left)) {
                members.push_back(std::move(f));
            }
            for (std::string& n : lane_labels(t, left)) left_all.push_back(std::move(n));
        }
    }
    if (members.empty()) {
        why = std::string("the picked clips are gone; nothing was ") + nothing_was;
        return false;
    }
    const int top = rows.begin()->first, lead = sel_.track;
    const bool linked = linked_only();
    if (!submit_compound(std::move(members), gesture, nothing_was, why)) return false;
    note_left_behind(gesture, left_all);
    sel_.insertion = earliest;
    set_picks({}, kNoId, linked ? lead : top);
    if (linked) link_rows(lead);   // a paste comes back on the whole group
    return true;
}

bool EditController::duplicate_picks(std::string& why) {
    if (shuffle_refuses_picks("duplicated", why)) return false;
    Clipboard clip;
    if (!copy_picks(clip, "duplicated", why)) return false;
    const auto rows = by_row(snapshot(), live_picks(sel_));
    Frames a = kMaxInteger;
    for (const auto& [row, regions] : rows) {
        for (const Region* r : regions) a = std::min(a, r->position);
    }
    const int top = rows.begin()->first;
    const Frames at = a + clip.length();
    std::vector<Member> members;
    const auto next = [this]() { return doc_.reserve_id(); };
    std::vector<Id> set;
    Id primary = kNoId;
    for (std::size_t i = 0; i < clip.lanes.size(); ++i) {
        const Clip& lane = clip.lanes[i];
        if (lane.empty()) continue;
        const int row = top + static_cast<int>(i);
        if (refuses_frozen(row, "duplicated", why)) return false;
        const Playlist& p = *active(track(row));
        clear_spans(p, spans_of(lane, at), next, members);
        const std::size_t mark = members.size();
        paste_clip(p, at, lane, next, members, false);
        const std::vector<Id> placed = placed_ids(members, mark);
        for (std::size_t k = 0; k < placed.size() && k < lane.regions.size(); ++k) {
            if (lane.regions[k].id == sel_.region) primary = placed[k];
            set.push_back(placed[k]);
        }
    }
    const std::vector<std::string> lanes = lanes_under_selection();
    if (!submit_compound(std::move(members), "Duplicate", "duplicated", why)) return false;
    follow_notice_.clear();
    note_not_carried("Duplicate", lanes);
    set_picks(set, primary, top);
    return true;
}

bool EditController::nudge_picks(int direction, std::string& why) {
    const Region* r = find_region(snapshot(), sel_.region);
    Frames delta = nudge_.target(r->position, direction, grid_, snapshot().settings) - r->position;
    for (const Id id : live_picks(sel_)) {
        delta = std::max(delta, -find_region(snapshot(), id)->position);
    }
    if (delta == 0) {
        why = "a picked clip is already at the session start";
        return false;
    }
    Drag d;
    d.track = sel_.track;
    d.region = r->id;
    d.orig_start = r->position;
    d.start = r->position + delta;
    return release_picks_drag(d, why);
}

}  // namespace sonora::ui
