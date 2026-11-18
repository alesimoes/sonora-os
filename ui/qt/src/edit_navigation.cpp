// SPDX-License-Identifier: GPL-3.0-or-later
//
// Moving the edit cursor by keyboard: to the next / previous clip boundary
// (Tab, Ctrl+Tab) and to a memory location by number. Part of
// EditController (edit_controller.h).
#include "edit_navigation.h"

#include "clip_edges.h"
#include "edit_controller.h"
#include "model_access.h"

namespace sonora::ui {

using namespace model;

const Marker* marker_for_number(const MarkerList& list, int number) {
    if (number < 1 || static_cast<std::size_t>(number) > list.markers.size()) return nullptr;
    return &list.markers[static_cast<std::size_t>(number - 1)];
}

namespace {

std::vector<const Playlist*> main_playlists(const Snapshot& snap, const std::vector<int>& picked) {
    std::vector<const Playlist*> out;
    const auto& tracks = snap.edit->tracks;
    if (picked.empty()) {
        for (const auto& t : tracks) out.push_back(active_playlist(t.get()));
        return out;
    }
    for (const int i : picked) {
        if (i >= 0 && static_cast<std::size_t>(i) < tracks.size()) {
            out.push_back(active_playlist(tracks[static_cast<std::size_t>(i)].get()));
        }
    }
    return out;
}

}  // namespace

bool EditController::go_to_clip_boundary(bool forward, std::string& why) {
    const auto lists = main_playlists(snapshot(), selected_tracks());
    const std::optional<Frames> edge = forward
        ? clip_edge_after(lists, sel_.has_range() ? sel_.end : sel_.insertion)
        : clip_edge_before(lists, sel_.has_range() ? sel_.start : sel_.insertion);
    if (!edge) {
        why = "No further clip boundary";
        return false;
    }
    // The track selection is left as it is: moving the cursor must not narrow
    // the tracks the next press looks at.
    locate_to(*edge);
    return true;
}

bool EditController::go_next_clip_boundary(std::string& why) {
    return go_to_clip_boundary(true, why);
}

bool EditController::go_prev_clip_boundary(std::string& why) {
    return go_to_clip_boundary(false, why);
}

bool EditController::recall_marker_number(int number, std::string& why) {
    const Marker* m = marker_for_number(markers(), number);
    if (m == nullptr) {
        why = "No memory location " + std::to_string(number);
        return false;
    }
    return recall_marker(m->id, why);
}

}  // namespace sonora::ui
