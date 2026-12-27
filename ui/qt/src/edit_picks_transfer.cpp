// SPDX-License-Identifier: GPL-3.0-or-later
//
// Picked clips dropped on other tracks, or copied with Ctrl or Alt: every one
// goes the same number of visible tracks and frames, or none does. As one
// clip's transfer (edit_region_drag.cpp, ADR-0375), in one Compound.
#include <algorithm>
#include <map>

#include "edit_clipboard.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "range_targets.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

struct Lane {
    const TrackEdit* from = nullptr;
    const TrackEdit* into = nullptr;
    Frames first = 0;
    Clip clip;   // the picked clips of `from`, positions from `first`
};

// Why `from`'s clips cannot land on `into`, empty when they can.
std::string lane_problem(const TrackEdit& from, const TrackEdit& into, bool copy) {
    if (from.kind == TrackKind::Midi) return "a MIDI clip moves along its own track only";
    if (into.kind == TrackKind::Midi) return into.name + " is a MIDI track and cannot take audio";
    if (active(&into) == nullptr) return into.name + " has no playlist to take the clip";
    if (!copy && active(&from)->freeze) return from.name + " is frozen; unfreeze it first";
    if (active(&into)->freeze) return into.name + " is frozen; unfreeze it first";
    // No down-mix and no split: the material would change without a word.
    if (from.channels != into.channels) {
        return "a clip of " + from.name + " has " + std::to_string(from.channels) +
               " channel(s) and " + into.name + " has " + std::to_string(into.channels);
    }
    return {};
}

}  // namespace

bool EditController::transfer_picks(const Drag& d, int rows, std::string& why) {
    const bool copy = d.copy;
    const std::string nothing = copy ? ". Nothing was copied." : ". Nothing was moved.";
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    const Frames delta = d.start - d.orig_start;
    std::map<int, std::vector<Id>> by_track;
    std::vector<Id> ids;
    for (const Id id : live_picks(sel_)) {
        for (const Id member : unit_of(snapshot(), id)) {
            if (std::find(ids.begin(), ids.end(), member) != ids.end()) continue;
            const TrackEdit* t = nullptr;
            find_region(snapshot(), member, &t);
            ids.push_back(member);
            by_track[track_index(snapshot(), t->id)].push_back(member);
        }
    }
    const auto in_picks = [&ids](Id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    std::vector<Lane> lanes;
    for (const auto& [row, regions] : by_track) {
        Lane l;
        l.from = track(row);
        const int dest = rows == 0 ? row : visible_row(view_, row, rows, n);
        if (dest < 0) {
            why = "there is no visible track there for the clip of " + l.from->name + nothing;
            return false;
        }
        l.into = track(dest);
        const std::string problem = lane_problem(*l.from, *l.into, copy);
        if (!problem.empty()) {
            why = problem + nothing;
            return false;
        }
        Frames last = 0;
        l.first = kMaxInteger;
        for (const Id id : regions) {
            const Region* r = find_region(snapshot(), id);
            l.first = std::min(l.first, r->position);
            last = std::max(last, r->end());
        }
        copy_range(snapshot(), *l.from, l.first, last, l.clip);
        keep_only(l.clip, in_picks);
        lanes.push_back(std::move(l));
    }
    std::vector<Member> members;
    const auto next = [this]() { return doc_.reserve_id(); };
    if (!copy) {
        for (const Lane& l : lanes) {
            for (const Region& r : l.clip.regions) {
                members.push_back(RemoveRegion{active(l.from)->id, r.id});
            }
        }
    }
    std::map<Id, Id> renamed;
    for (const Lane& l : lanes) {
        // What is moving away is not there to be cleared.
        Playlist dst = *active(l.into);
        if (!copy) {
            dst.regions.erase(std::remove_if(dst.regions.begin(), dst.regions.end(),
                                             [&](const Region& r) { return in_picks(r.id); }),
                              dst.regions.end());
        }
        clear_spans(dst, spans_of(l.clip, l.first + delta), next, members);
        const std::size_t mark = members.size();
        paste_clip(dst, l.first + delta, l.clip, next, members, false);
        const std::vector<Id> placed = placed_ids(members, mark);
        // A group or loop stays one on the destination.
        std::map<Id, std::vector<ClipGroupMember>> groups;
        for (std::size_t i = 0; i < placed.size() && i < l.clip.regions.size(); ++i) {
            const Region& orig = l.clip.regions[i];
            renamed[orig.id] = placed[i];
            if (orig.clip_group != 0) {
                groups[orig.clip_group].push_back(ClipGroupMember{placed[i], orig.loop});
            }
        }
        for (auto& [leader, group] : groups) {
            if (group.size() < 2) continue;
            const Id head = renamed.count(leader) != 0 ? renamed[leader] : group.front().region;
            members.push_back(SetClipGroup{dst.id, head, std::move(group)});
        }
    }
    const char* gesture = copy ? "Copy Clips" : "Move Clips";
    if (!submit_compound(std::move(members), gesture, copy ? "copied" : "moved", why)) return false;
    // The clips stay where they were on every member: none is out of step.
    if (copy && rows != 0) link_notice_.clear();
    std::vector<Id> set;
    for (const Id id : ids) {
        if (renamed.count(id) != 0) set.push_back(renamed[id]);
    }
    set_picks(set, renamed[d.region], d.track);
    why.clear();
    return true;
}

}  // namespace sonora::ui
