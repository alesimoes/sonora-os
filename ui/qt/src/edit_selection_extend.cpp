// SPDX-License-Identifier: GPL-3.0-or-later
//
// Growing the selection from the keyboard: to the next or previous clip
// boundary (Shift+Tab, Ctrl+Shift+Tab) and to the session's start or end
// (Shift+Return, Alt+Shift+Return). The tracks selected stay selected and the
// playhead does not move: only the range grows.
#include <optional>

#include "clip_edges.h"
#include "edit_controller.h"

namespace sonora::ui {

using namespace model;

bool EditController::extend_range(Frames a, Frames b, Frames show, std::string& why) {
    if (track(sel_.track) == nullptr) {
        why = "select a track first; the selection was not extended";
        return false;
    }
    sel_.region = kNoId;
    sel_.objects.clear();
    sel_.point = -1;
    sel_.start = sel_.insertion = a;
    sel_.end = b;
    reveal(show);
    return true;
}

bool EditController::extend_to_clip_boundary(bool forward, std::string& why) {
    std::vector<const Playlist*> lists;
    for (const int i : selected_tracks()) lists.push_back(active_playlist(track(i)));
    if (lists.empty()) {
        why = "select a track first; the selection was not extended";
        return false;
    }
    const Frames a = sel_.has_range() ? sel_.start : sel_.insertion;
    const Frames b = sel_.has_range() ? sel_.end : sel_.insertion;
    const std::optional<Frames> edge =
        forward ? clip_edge_after(lists, b) : clip_edge_before(lists, a);
    if (!edge) {
        why = "No further clip boundary";
        return false;
    }
    return forward ? extend_range(a, *edge, *edge, why) : extend_range(*edge, b, *edge, why);
}

bool EditController::extend_to_session(bool to_end, std::string& why) {
    const Frames a = sel_.has_range() ? sel_.start : sel_.insertion;
    const Frames b = sel_.has_range() ? sel_.end : sel_.insertion;
    const Frames edge = to_end ? session_end() : 0;
    if (to_end ? edge <= b : a <= edge) {
        why = to_end ? "the selection already reaches the end of the session"
                     : "the selection already reaches the start of the session";
        return false;
    }
    return to_end ? extend_range(a, edge, edge, why) : extend_range(edge, b, edge, why);
}

}  // namespace sonora::ui
