// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "timeline_scene.h"

namespace sonora::ui {

// A range dragged to another track or time (ADR-0368): where the drop would
// land, as the selection's fill with a dashed outline on the destination
// rows, and "Copy" while Alt makes it a copy. Nothing when no range drag is
// in the hand or it would land where it is.
void draw_range_ghost(const model::Snapshot& s, const ViewState& v, const Selection& sel,
                      const Drag& drag, Scene& out);

}  // namespace sonora::ui
