// SPDX-License-Identifier: GPL-3.0-or-later
//
// Edit view navigation state (ADR-0374): why the view moved, the zoom anchor
// policy and what the playhead follow needs to know. Light on purpose:
// edit_controller.h includes it.
#pragma once

#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// Every write of the view's scroll names one of these; a click is not one of
// them, so a view that moved on a click shows its cause in EditController::view_log().
enum class ViewCause {
    Zoom,          // zoom_in/out/by, the keys, the buttons, Ctrl+wheel
    Wheel,         // the wheel and trackpad pan
    Pan,           // scroll bar, scroll_to_frame
    Follow,        // the playhead paged the view while rolling
    Reveal,        // a locate brought the frame on screen
    MarkerRecall,  // a marker's remembered view
    ViewTool,      // the Zoomer
    DragEdge,      // a drag held past the lanes' edge
    Resize,        // the viewport changed size
    Row,           // vertical: a row scrolled to, a row kept on screen, vertical zoom
    Fit,           // zoom to session / selection / toggle
    Clamp,         // floor at 0, ceiling at the last lane
    Reset          // a session opened
};

const char* view_cause_name(ViewCause c);

// Where Zoom In/Out hold still (Preferences > Editing > Zoom anchors on).
enum class ZoomAnchor { Centre, SelectionOrPlayhead };
const char* zoom_anchor_name(ZoomAnchor a);

struct ViewLogEntry {
    ViewCause cause;
    double scroll;
    double scroll_y;
};

// The controller's one member for all of it.
struct ViewNav {
    static constexpr std::size_t kLogSize = 16;
    static constexpr int kFollowHoldTicks = 30;   // transport ticks, not time
    ZoomAnchor zoom_anchor = ZoomAnchor::Centre;
    bool rolling = false;
    model::Frames playhead = 0;
    // After a locate moved the view the transport snapshot still names the old
    // playhead; follow() must not page back to it (ADR-0374).
    int follow_hold = 0;
    // The vertical position the operator asked for; a resize that squeezes
    // the lanes and gives the room back returns to it.
    double wish_scroll_y = 0.0;
    std::vector<ViewLogEntry> log;
};

}  // namespace sonora::ui
