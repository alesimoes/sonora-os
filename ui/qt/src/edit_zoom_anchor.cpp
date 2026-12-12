// SPDX-License-Identifier: GPL-3.0-or-later
#include "edit_zoom_anchor.h"

#include "edit_controller.h"

namespace sonora::ui {

const char* zoom_anchor_name(ZoomAnchor a) {
    return a == ZoomAnchor::Centre ? "Centre" : "Selection or playhead";
}

double zoom_anchor_x(const ViewState& view, const Selection& sel, ZoomAnchor policy, bool rolling,
                     model::Frames playhead) {
    const double centre = view.width / 2;
    if (policy == ZoomAnchor::Centre) return centre;
    model::Frames frame = sel.insertion;
    if (rolling) frame = playhead;
    else if (sel.has_range()) frame = sel.start + (sel.end - sel.start) / 2;
    const double x = view.x_of(frame);
    return x >= 0 && x <= view.width ? x : centre;
}

}  // namespace sonora::ui
