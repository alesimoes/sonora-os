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
    const TrackEdit* t = track(index);
    if (t == nullptr) {
        why = no_track(index);
        return false;
    }
    if (!submit(RemoveTrack{t->id}, why)) return false;
    // The track that took its row, or the one above at the bottom; the
    // insertion point stays where it was.
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    sel_.region = kNoId;
    sel_.start = sel_.end = sel_.insertion;
    sel_.tracks = 1;
    sel_.track = n > 0 ? std::min(index, n - 1) : -1;
    return true;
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
    if (!submit(ReorderTracks{std::move(order)}, why)) return false;
    if (selected) sel_.track = to;
    return true;
}

}  // namespace sonora::ui
