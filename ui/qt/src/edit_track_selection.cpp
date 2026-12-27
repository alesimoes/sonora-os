// SPDX-License-Identifier: GPL-3.0-or-later
//
// Selecting tracks by their names, as Pro Tools does: a click, Shift-click
// for a run, Ctrl-click to add or take one away. The Edit selection used to
// be one run from `track` down, and a click on a name always replaced it
// with that one track, so a set of tracks to group could only be reached
// by a Selector drag across lanes. Selection::picked holds the set when it
// is not one run.
#include <algorithm>

#include "edit_controller.h"
#include "model_access.h"
#include "range_targets.h"
#include "sonora/model/groups.h"

namespace sonora::ui {

using namespace model;

std::vector<int> EditController::selected_tracks() const {
    return range_targets(sel_, static_cast<int>(snapshot().edit->tracks.size()));
}

bool EditController::select_tracks(std::vector<int> indices) {
    indices.erase(std::remove_if(indices.begin(), indices.end(),
                                 [this](int i) { return track(i) == nullptr; }),
                  indices.end());
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    if (indices.empty()) return false;
    select_track(indices.front());
    const bool run = indices.back() - indices.front() + 1 == static_cast<int>(indices.size());
    if (run) {
        sel_.tracks = static_cast<int>(indices.size());
    } else {
        sel_.picked = std::move(indices);
    }
    return true;
}

void EditController::click_track(int index, bool shift, bool ctrl) {
    if (track(index) == nullptr) return;
    if (ctrl) {
        std::vector<int> now = selected_tracks();
        const auto it = std::find(now.begin(), now.end(), index);
        if (it != now.end()) {
            now.erase(it);
        } else {
            now.push_back(index);
        }
        if (now.empty()) {
            select_track(index);
            sel_.track = -1;
            return;
        }
        select_tracks(std::move(now));
        return;
    }
    if (shift && sel_.track >= 0) {
        const std::vector<int> now = selected_tracks();
        const int from = std::min(index, now.empty() ? index : now.front());
        const int to = std::max(index, now.empty() ? index : now.back());
        std::vector<int> run;
        for (int i = from; i <= to; ++i) {
            if (i == index || !view_.row_hidden(i)) run.push_back(i);
        }
        select_tracks(std::move(run));
        return;
    }
    // The groups that link selection select all their members, one hop
    // (ADR-0041, ADR-0287).
    const Id id = track(index)->id;
    Group linked;
    linked.members = group_peers(*snapshot().edit, id, kGroupSelection);
    if (!linked.members.empty()) {
        linked.members.push_back(id);
        select_tracks(group_positions(*snapshot().edit, linked));
        return;
    }
    select_track(index);
}

std::vector<Id> EditController::dropped_order(std::vector<int> moved, int before) const {
    const std::vector<Id> order = track_order(*snapshot().edit);
    const int n = static_cast<int>(order.size());
    std::sort(moved.begin(), moved.end());
    moved.erase(std::unique(moved.begin(), moved.end()), moved.end());
    moved.erase(std::remove_if(moved.begin(), moved.end(), [n](int i) { return i < 0 || i >= n; }),
                moved.end());
    before = std::clamp(before, 0, n);
    std::vector<Id> out, carried;
    std::size_t at = 0;
    for (int i = 0; i < n; ++i) {
        if (i == before) at = out.size();
        if (std::binary_search(moved.begin(), moved.end(), i)) {
            carried.push_back(order[static_cast<std::size_t>(i)]);
        } else {
            out.push_back(order[static_cast<std::size_t>(i)]);
        }
    }
    if (before == n) at = out.size();
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(at), carried.begin(), carried.end());
    return out;
}

bool EditController::move_tracks(std::vector<int> moved, int before, std::string& why) {
    if (moved.empty()) {
        why = "no track is selected";
        return false;
    }
    for (const int i : moved) {
        if (track(i) == nullptr) {
            why = "there is no track " + std::to_string(i + 1);
            return false;
        }
    }
    const std::vector<Id> order = dropped_order(moved, before);
    if (order == track_order(*snapshot().edit)) return true;
    std::vector<Id> ids;
    for (const int i : moved) ids.push_back(track(i)->id);
    if (!submit(ReorderTracks{order}, why)) return false;
    std::vector<int> now;
    for (const Id id : ids) now.push_back(track_index(snapshot(), id));
    select_tracks(std::move(now));
    return true;
}

bool EditController::select_next_track(int delta, std::string& why) {
    refresh_rows();
    const int n = static_cast<int>(snapshot().edit->tracks.size());
    if (n == 0) {
        why = "the session has no tracks";
        return false;
    }
    // Past the tracks an Edit group selects with this one, or it would never leave.
    const int from = lead_track();
    const std::vector<int> rows = selected_tracks();
    const bool linked = rows.size() > 1 && rows == linked_rows({from});
    const auto held = [&](int i) {
        return linked && std::find(rows.begin(), rows.end(), i) != rows.end();
    };
    int next = from < 0 ? 0 : std::clamp(from + delta, 0, n - 1);
    // A hidden track is not on screen to land on (ADR-0106).
    const int step = delta < 0 ? -1 : 1;
    while (next >= 0 && next < n && (view_.row_hidden(next) || held(next))) next += step;
    if (next < 0 || next >= n) {
        why = "no visible track that way";
        return false;
    }
    // A time range goes along, so Cut, Down, Paste keeps x..y (ADR-0368).
    const Selection was = sel_;
    select_track(next);
    if (was.has_range() && was.region == kNoId && was.autolane < 0) {
        sel_.start = sel_.insertion = was.start;
        sel_.end = was.end;
    }
    link_rows(next);
    // Keep the selected lane on screen.
    const double y = view_.y_of_track(next);
    if (y < 0) set_scroll_y(ViewCause::Row, view_.scroll_y + y);
    else if (y + view_.row_h(next) > view_.height)
        set_scroll_y(ViewCause::Row, view_.scroll_y + y + view_.row_h(next) - view_.height);
    clamp_scroll(ViewCause::Row);
    return true;
}

}  // namespace sonora::ui
