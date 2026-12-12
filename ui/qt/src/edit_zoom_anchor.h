// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which pixel Zoom In/Out keep still (ADR-0374).
#pragma once

#include "edit_view_scroll.h"

namespace sonora::ui {

struct ViewState;
struct Selection;

// Centre: the middle of the track area. SelectionOrPlayhead: the playhead
// while rolling, else the middle of a range, else the insertion point, when
// it is on screen; the middle otherwise. Ctrl+wheel and the Zoomer use the
// pointer and do not come here.
double zoom_anchor_x(const ViewState& view, const Selection& sel, ZoomAnchor policy, bool rolling,
                     model::Frames playhead);

}  // namespace sonora::ui
