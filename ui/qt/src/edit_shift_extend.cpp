// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shift-click with the Selector, or where the Smart Tool selects time: the
// selection grows, or shrinks, to the pointer instead of starting again.
#include <algorithm>
#include <cstdlib>
#include <utility>

#include "edit_controller.h"
#include "range_targets.h"

namespace sonora::ui {

using namespace model;

bool EditController::press_extend(const Selection& before, const Hit& h, double x) {
    std::vector<int> rows =
        range_targets(before, static_cast<int>(snapshot().edit->tracks.size()));
    const bool clips = linked_only(before);
    // The operator's own, without what an Edit group added.
    std::vector<int> mine = rows;
    if (!before.chosen.empty()) {
        const Selection now = std::exchange(sel_, before);
        mine = chosen_tracks();
        sel_ = now;
    }
    if (clips) rows = linked_rows(std::move(rows));
    if (rows.empty() || before.autolane >= 0) return false;
    const Frames at = snapped(view_.frame_at(x));
    // The end that stays: the far one, or inside the range the further one.
    Frames anchor = before.insertion;
    if (before.has_range()) {
        anchor = std::llabs(at - before.start) < std::llabs(at - before.end) ? before.end
                                                                             : before.start;
    }
    // A track and its Edit group: a drag from here is one from that track.
    const bool linked = rows == linked_rows({h.track});
    sel_ = before;
    if (clips) {
        set_rows(rows);
        keep_choice(mine);
    }
    sel_.region = kNoId;
    sel_.point = -1;
    sel_.objects.clear();
    const int first = std::min(mine.front(), h.track), last = std::max(mine.back(), h.track);
    // On a track already selected the tracks stay, a picked set included.
    if (std::find(rows.begin(), rows.end(), h.track) == rows.end()) {
        sel_.picked.clear();
        sel_.chosen.clear();
        sel_.track = first;
        sel_.tracks = last - first + 1;
    }
    sel_.start = sel_.insertion = std::min(anchor, at);
    sel_.end = std::max(anchor, at);
    link_rows(h.track);
    // Dragged on, it is a range drag from the anchor.
    drag_.kind = Drag::Kind::Range;
    drag_.track = linked ? h.track : h.track <= mine.front() ? last : first;
    drag_.track_end = h.track;
    drag_.press_frame = anchor;
    drag_.start = sel_.start;
    drag_.end = sel_.end;
    return true;
}

}  // namespace sonora::ui
