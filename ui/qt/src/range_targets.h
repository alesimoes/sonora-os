// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one rule for which tracks a time range reaches (ADR-0363 section 3):
// the picked tracks when they are not one run, else the run from the
// selection's first track. Range edits read this, never span() or `picked`
// on their own, so a Ctrl-clicked set is honoured everywhere alike.
#pragma once

#include <vector>

#include "edit_controller.h"

namespace sonora::ui {

// Display indices, ascending, each below `track_count`; empty when nothing
// is selected. A stale `picked` (another gesture moved the selection since)
// is ignored in favour of the run it left.
std::vector<int> range_targets(const Selection& sel, int track_count);

// The row `steps` visible rows from `from` (negative: up), stepping over
// hidden rows as select_next_track does (ADR-0368); -1 when it runs off the
// first or last track.
int visible_row(const ViewState& v, int from, int steps, int track_count);

// How many visible rows lie from `from` to `to` (negative: up): the step a
// drag from one row to the other makes.
// The row a range or clip dragged from `from` would drop on at pointer `y`:
// the lane under it; past the last lane the last track; above the first (the
// rulers) no other track, so `from` itself (ADR-0375).
int drop_row(const ViewState& v, double y, int from, int track_count);

int visible_steps(const ViewState& v, int from, int to);

}  // namespace sonora::ui
