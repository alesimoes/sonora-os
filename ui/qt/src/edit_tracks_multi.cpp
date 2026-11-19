// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track menu on several selected tracks (they need not be one run):
// Duplicate puts the copies after the last one, Mute and Solo spread one
// state. The one-track commands are in edit_tracks.cpp and edit_history_mix.cpp.
#include <algorithm>

#include "edit_controller.h"
#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

void sorted_unique(std::vector<int>& rows) {
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
}

}  // namespace

bool EditController::duplicate_tracks(std::vector<int> rows, std::string& why) {
    sorted_unique(rows);
    if (rows.size() == 1) return duplicate_track(rows.front(), why);
    if (rows.empty() || track(rows.front()) == nullptr) {
        why = no_track(rows.empty() ? -1 : rows.front());
        return false;
    }
    std::vector<Id> order = track_order(*snapshot().edit);
    std::vector<Member> members;
    std::vector<Id> copies;
    for (const int r : rows) {
        const TrackEdit* t = track(r);
        if (t == nullptr) {
            why = no_track(r);
            return false;
        }
        DuplicateTrack d;
        d.source = t->id;
        d.name = duplicate_track_name(snapshot(), t->id);
        const std::size_t ids = duplicate_track_ids(snapshot(), d);
        // Each copy's objects take the ids after its track, one by one.
        d.track = doc_.reserve_id();
        for (std::size_t i = 1; i < ids; ++i) doc_.reserve_id();
        copies.push_back(d.track);
        members.push_back(d);
    }
    if (members.size() + 1 > kMaxCompoundMembers) {
        why = "one step holds " + std::to_string(kMaxCompoundMembers - 1) +
              " tracks; select fewer tracks. Nothing was duplicated.";
        return false;
    }
    // The copies, in the order of their tracks, below the last one picked.
    const std::size_t last = static_cast<std::size_t>(rows.back());
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(last + 1), copies.begin(), copies.end());
    members.push_back(ReorderTracks{std::move(order)});
    if (!submit(Compound{std::move(members), "Duplicate Tracks"}, why)) return false;
    std::vector<int> made;
    for (std::size_t i = 0; i < copies.size(); ++i) made.push_back(rows.back() + 1 + static_cast<int>(i));
    select_tracks(std::move(made));
    return true;
}

namespace {

// The flag a track holds now, or false when it has no mix (the toggle then
// says why it was refused).
bool held(const Snapshot& s, const TrackEdit* t, bool solo) {
    const TrackMix* m = t != nullptr ? s.mix.find(t->id) : nullptr;
    return m != nullptr && (solo ? m->solo : m->mute);
}

}  // namespace

bool EditController::spread_mute(int reference, const std::vector<int>& rows, std::string& why) {
    const bool want = !held(snapshot(), track(reference), false);
    for (const int r : rows) {
        if (held(snapshot(), track(r), false) != want && !toggle_mute(r, why)) return false;
    }
    return true;
}

bool EditController::spread_solo(int reference, const std::vector<int>& rows, std::string& why) {
    const bool want = !held(snapshot(), track(reference), true);
    for (const int r : rows) {
        if (held(snapshot(), track(r), true) != want && !toggle_solo(r, why)) return false;
    }
    return true;
}

}  // namespace sonora::ui
