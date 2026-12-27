// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track menu: new, duplicate, delete and move.
#include "edit_controller.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

bool EditController::duplicate_track(int index, std::string& why) {
    const TrackEdit* t = track(index);
    if (t == nullptr) {
        why = no_track(index);
        return false;
    }
    DuplicateTrack d;
    d.source = t->id;
    d.name = duplicate_track_name(snapshot(), t->id);
    const std::size_t ids = duplicate_track_ids(snapshot(), d);
    // The copy's objects take the ids after `track`, one by one.
    d.track = doc_.reserve_id();
    for (std::size_t i = 1; i < ids; ++i) doc_.reserve_id();
    if (!submit(d, why)) return false;
    select_track(index + 1);
    return true;
}

bool EditController::delete_track(int index, std::string& why) {
    return delete_tracks(index, 1, why);
}

bool EditController::delete_tracks(int first, int count, std::string& why) {
    if (track(first) == nullptr) {
        why = no_track(first);
        return false;
    }
    const int n0 = static_cast<int>(snapshot().edit->tracks.size());
    count = std::clamp(count, 1, n0 - first);
    std::vector<int> rows;
    for (int i = 0; i < count; ++i) rows.push_back(first + i);
    return delete_track_rows(std::move(rows), why);
}

bool EditController::delete_track_rows(std::vector<int> rows, std::string& why) {
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    if (rows.empty() || track(rows.front()) == nullptr) {
        why = no_track(rows.empty() ? -1 : rows.front());
        return false;
    }
    std::vector<Member> members;
    for (const int r : rows) {
        if (track(r) == nullptr) {
            why = no_track(r);
            return false;
        }
        members.push_back(RemoveTrack{track(r)->id});
    }
    // One track stays the plain RemoveTrack step; several are one compound,
    // one undo, as one Delete on a selection is one gesture.
    const bool ok = members.size() == 1
                        ? submit(to_operation(members.front()), why)
                        : submit(Compound{std::move(members), "Delete Tracks"}, why);
    if (!ok) return false;
    // The track that took its row, or the one above at the bottom; the
    // insertion point stays where it was.
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    sel_.region = kNoId;
    sel_.start = sel_.end = sel_.insertion;
    sel_.tracks = 1;
    sel_.chosen.clear();
    sel_.picked.clear();
    sel_.track = n > 0 ? std::min(rows.front(), n - 1) : -1;
    return true;
}

TracksAtRisk EditController::delete_risk(int first, int count) const {
    std::vector<int> rows;
    for (int i = std::max(first, 0); i < first + count; ++i) rows.push_back(i);
    return delete_risk_rows(rows);
}

TracksAtRisk EditController::delete_risk_rows(const std::vector<int>& rows) const {
    TracksAtRisk risk;
    for (const int i : rows) {
        if (track(i) == nullptr) continue;
        ++risk.tracks;
        for (const auto& p : track(i)->playlists) risk.clips += static_cast<int>(p->regions.size());
    }
    return risk;
}

bool EditController::move_track(int index, int delta, std::string& why) {
    const TrackEdit* t = track(index);
    if (t == nullptr) {
        why = no_track(index);
        return false;
    }
    const int to = index + delta;
    if (track(to) == nullptr) {
        why = "\"" + t->name + "\" is already the " + (delta < 0 ? "top" : "bottom") + " track";
        return false;
    }
    std::vector<Id> order = track_order(*snapshot().edit);
    std::swap(order[static_cast<std::size_t>(index)], order[static_cast<std::size_t>(to)]);
    const bool selected = sel_.track == index;
    // Several selected tracks (an Edit group's, say) are kept by who they are.
    std::vector<Id> ids;
    for (const int i : selected_tracks()) ids.push_back(track(i)->id);
    std::vector<Id> chosen;
    for (const int i : chosen_tracks()) chosen.push_back(track(i)->id);
    if (!submit(ReorderTracks{std::move(order)}, why)) return false;
    if (ids.size() > 1) {
        const auto rows_now = [this](const std::vector<Id>& of) {
            std::vector<int> rows;
            for (const Id id : of) rows.push_back(track_index(snapshot(), id));
            std::sort(rows.begin(), rows.end());
            return rows;
        };
        set_rows(rows_now(ids));
        keep_choice(rows_now(chosen));
        sel_.lead = to;
        return true;
    }
    if (selected) sel_.track = to;
    return true;
}

}  // namespace sonora::ui
