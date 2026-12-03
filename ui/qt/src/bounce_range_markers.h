// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's RANGE from a timeline marker (ADR-0302 amendment).
// Pure and Qt-free, like bounce_range.h. A range marker (a memory location
// with a selection) is its own range; a point marker runs to the next marker
// that starts after it, or to the session's end for the last one, so a
// session cut into sections by plain markers bounces one section per pick.
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// The marker's [start, end); false with `why` when it names no range: no
// markers at all, the id is gone, the range is empty, or it starts at or past
// the session's end (nothing would be in the file).
bool bounce_marker_bounds(const std::vector<model::Marker>& markers, model::Id id,
                          model::Frames session_end, model::Frames& start, model::Frames& end,
                          std::string& why);

// The range marker named "bounce" (any case) the window opens on, else 0.
// The owner keeps one such marker per session for the mix he delivers.
model::Id default_bounce_marker(const std::vector<model::Marker>& markers);

}  // namespace sonora::ui
