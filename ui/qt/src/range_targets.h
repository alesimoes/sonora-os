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

}  // namespace sonora::ui
