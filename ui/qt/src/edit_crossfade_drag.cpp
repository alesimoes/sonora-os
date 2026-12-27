// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Smart Tool's crossfade: a drag from the cut between two butted clips,
// along the lower half of the lane, as in Pro Tools. The range dragged out
// starts at the cut, so it is a pre or post crossfade by the side it goes to;
// the release hands it to fade_selection, which fits it to the handles.
#include "edit_controller.h"

#include <algorithm>

#include "edit_controller_detail.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

const Region* ending_at(const Playlist& p, Frames cut) {
    for (const Region& r : p.regions) {
        if (r.end() == cut) return &r;
    }
    return nullptr;
}

const Region* starting_at(const Playlist& p, Frames cut) {
    for (const Region& r : p.regions) {
        if (r.position == cut) return &r;
    }
    return nullptr;
}

}  // namespace

bool EditController::cut_zone(int row, const Region& r, double x, double x0, double x1) const {
    const TrackEdit* t = track(row);
    if (t == nullptr) return false;
    const double near = std::min(kFadeZonePx, (x1 - x0) / 4);
    const Playlist& p = *active(t);
    if (x - x0 <= near) return ending_at(p, r.position) != nullptr;
    if (x1 - x <= near) return starting_at(p, r.end()) != nullptr;
    return false;
}

std::vector<int> EditController::rows_with_cut(int row, Frames cut) const {
    std::vector<int> rows = linked_rows({row});
    rows.erase(std::remove_if(rows.begin(), rows.end(),
                              [&](int i) {
                                  const Playlist* p = active(track(i));
                                  return i != row && (p == nullptr || !ending_at(*p, cut) ||
                                                      !starting_at(*p, cut));
                              }),
               rows.end());
    return rows;
}

bool EditController::press_crossfade(const Hit& h, double x) {
    const TrackEdit* t = nullptr;
    const Region* r = find_region(snapshot(), h.region, &t);
    if (r == nullptr) return true;
    const Playlist& p = *active(t);
    const bool at_start = x - view_.x_of(r->position) < view_.x_of(r->end()) - x;
    const Frames cut = at_start ? r->position : r->end();
    const Region* left = ending_at(p, cut);
    if (left == nullptr || starting_at(p, cut) == nullptr) return true;
    drag_.kind = Drag::Kind::Crossfade;
    drag_.track = drag_.track_end = h.track;
    drag_.press_x = x;
    drag_.press_frame = cut;
    drag_.region = left->id;
    drag_.orig_start = drag_.start = drag_.end = cut;
    drag_.rows = rows_with_cut(h.track, cut);
    return true;
}

void EditController::move_crossfade(double x) {
    const TrackEdit* t = track(drag_.track);
    if (t == nullptr) return;
    const Playlist& p = *active(t);
    const Frames cut = drag_.orig_start;
    const Region* l = ending_at(p, cut);
    const Region* r = starting_at(p, cut);
    if (l == nullptr || r == nullptr) return;
    const Frames f = std::clamp(snapped(view_.frame_at(x)), cut - l->length, cut + r->length);
    drag_.start = std::min(cut, f);
    drag_.end = std::max(cut, f);
}

bool EditController::release_crossfade(const Drag& d, std::string& why) {
    const TrackEdit* t = track(d.track);
    if (t == nullptr) return true;
    const Frames cut = d.orig_start;
    if (!d.moved || d.end <= d.start) {
        // A click on a cut that is crossfaded selects exactly that crossfade,
        // so Delete takes it away; on a bare cut it only places the cursor.
        for (const Crossfade& x : active(t)->crossfades) {
            const Region* r = region_on(*active(t), x.right);
            if (r == nullptr || r->position != cut) continue;
            Frames before = 0, after = 0;
            crossfade_extent(x, before, after);
            select_span(d.track, 1, cut - before, cut + after);
            // The same crossfade on the other members goes with it.
            std::vector<int> rows = d.rows;
            rows.erase(std::remove_if(rows.begin(), rows.end(),
                                      [this](int i) { return !exact_fade(i); }),
                       rows.end());
            set_rows(rows);
            keep_choice({d.track});
            return true;
        }
        select_span(d.track, 1, cut, cut);
        link_rows(d.track);
        return true;
    }
    select_span(d.track, 1, d.start, d.end);
    set_rows(d.rows);
    keep_choice({d.track});
    return fade_selection(why);
}

}  // namespace sonora::ui
