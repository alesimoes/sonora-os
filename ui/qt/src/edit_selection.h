// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Edit window has selected: interface state, never in the model.
#pragma once

#include <algorithm>
#include <vector>

#include "model_access.h"

namespace sonora::ui {

struct Selection {
    int track = -1;              // display index; -1 is none
    // How many tracks the insertion point or the range covers, from `track`
    // down, as a Selector drag across lanes or Select All leaves it (Pro
    // Tools' Edit selection on several tracks). A selected region is on
    // one track.
    int tracks = 1;
    model::Id region = kNoId;
    model::Frames insertion = 0;   // the edit cursor
    model::Frames start = 0, end = 0;  // a time range on those tracks; empty when equal
    // Automation: the lane of `track` (an index into the lanes a track
    // discloses) the range or the point belongs to, -1 for the track itself;
    // and that lane's point selected, -1 for none.
    int autolane = -1;
    int point = -1;
    // Tracks picked one by one with Ctrl-click on their names, ascending,
    // when they are not one run (`track` is then the first and `tracks` 1).
    // Empty for a run; EditController::selected_tracks() reads both.
    std::vector<int> picked;
    // The track the selection was made on when its Edit group spread it over
    // others (`track` is the topmost); -1, or not a selected track, for none.
    // EditController::lead_track() reads it.
    int lead = -1;
    // The tracks the operator selected, ascending, when an Edit group added
    // others to them; empty when every selected track is their own. Edits act
    // on all of them, track commands on these: EditController::chosen_tracks().
    std::vector<int> chosen;
    // Clips picked one by one with Shift or Ctrl (and by the Object grabber,
    // ADR-0376), on any tracks; a drag and the edits act on all of them.
    // `region` is one of them: the set lapses when anything else is selected.
    std::vector<model::Id> objects;

    bool picking() const {
        return std::find(objects.begin(), objects.end(), region) != objects.end();
    }
    bool has_object(model::Id id) const {
        return picking() && std::find(objects.begin(), objects.end(), id) != objects.end();
    }
    bool has_range() const { return end > start; }
    bool covers(int index) const { return index >= track && index < track + tracks; }
};

}  // namespace sonora::ui
