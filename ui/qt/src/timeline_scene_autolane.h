// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "timeline_scene.h"

namespace sonora::ui {

// A breakpoint drag or a Pencil stroke on an automation lane is live. While
// it is, that one lane is drawn in its own layer (ADR-0364 §5) and left out
// of the content layer, so a pointer move redraws one lane, not the timeline.
inline bool lane_drag_active(const Drag& d) {
    return (d.kind == Drag::Kind::Point || d.kind == Drag::Kind::Stroke) && d.track >= 0 &&
           d.autolane >= 0;
}
// True when `a` and `b` draw the same lane preview: the lane, the point in
// the hand and the stroke so far.
bool same_lane_drag(const Drag& a, const Drag& b);

// The dragged lane alone, for the drag layer; empty when no lane drag is live.
void build_drag_lane_scene(const model::Snapshot& s, const ViewState& v, const Selection& sel,
                           const Drag& drag, Scene& out);

// Appends lane `l` of track `i` to `out`. Used by build_timeline_scene.
void draw_autolane(const model::Snapshot& s, const model::TrackEdit& t, int i, int l, const ViewState& v,
                   const Selection& sel, const Drag& drag, Scene& out);

}  // namespace sonora::ui
