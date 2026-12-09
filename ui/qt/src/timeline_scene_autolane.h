// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "timeline_scene.h"

namespace sonora::ui {

// Appends lane `l` of track `i` to `out`. Used by build_timeline_scene.
void draw_autolane(const model::Snapshot& s, const model::TrackEdit& t, int i, int l, const ViewState& v,
                   const Selection& sel, const Drag& drag, Scene& out);

}  // namespace sonora::ui
