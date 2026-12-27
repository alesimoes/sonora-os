// SPDX-License-Identifier: GPL-3.0-or-later
//
// The only writers of ViewState::scroll and scroll_y (ADR-0374), so a view
// that moves always says why.
#include <algorithm>

#include "edit_controller.h"

namespace sonora::ui {

namespace {

constexpr double kEdgeMarginPx = 24.0;  // at the right edge
constexpr double kEdgeReachPx = 80.0;   // as fast as it gets from here out
constexpr double kEdgeGain = 0.4;       // pixels scrolled a tick, a pixel past

}  // namespace

const char* view_cause_name(ViewCause c) {
    switch (c) {
        case ViewCause::Zoom: return "Zoom";
        case ViewCause::Wheel: return "Wheel";
        case ViewCause::Pan: return "Pan";
        case ViewCause::Follow: return "Follow";
        case ViewCause::Reveal: return "Reveal";
        case ViewCause::MarkerRecall: return "MarkerRecall";
        case ViewCause::ViewTool: return "ViewTool";
        case ViewCause::DragEdge: return "DragEdge";
        case ViewCause::Resize: return "Resize";
        case ViewCause::Row: return "Row";
        case ViewCause::Fit: return "Fit";
        case ViewCause::Clamp: return "Clamp";
        case ViewCause::Reset: return "Reset";
    }
    return "?";
}

void EditController::log_view(ViewCause cause) {
    auto& log = nav_.log;
    if (log.size() >= ViewNav::kLogSize) log.erase(log.begin());
    log.push_back({cause, view_.scroll, view_.scroll_y});
}

void EditController::set_scroll(ViewCause cause, double frame) {
    if (frame == view_.scroll) return;
    view_.scroll = frame;
    log_view(cause);
}

void EditController::set_scroll_y(ViewCause cause, double pixels) {
    // A new session forgets the old wish even where nothing moves.
    if (cause == ViewCause::Reset) nav_.wish_scroll_y = pixels;
    // Unchanged (a horizontal zoom or pan clamping): the wish stays.
    if (pixels == view_.scroll_y) return;
    if (cause != ViewCause::Resize) nav_.wish_scroll_y = pixels;
    view_.scroll_y = pixels;
    log_view(cause);
}

void EditController::clamp_scroll(ViewCause cause) {
    set_scroll(cause, std::max(0.0, view_.scroll));
    // A resize must not forget where the operator had the lanes: a transient
    // short viewport squeezes scroll_y, and the room coming back restores it.
    const double want = cause == ViewCause::Resize ? nav_.wish_scroll_y : view_.scroll_y;
    set_scroll_y(cause, std::clamp(want, 0.0, max_scroll_y()));
}

bool EditController::edge_scroll(double x, double y) {
    // Only a drag that already moved, so a press near the edge holds still,
    // and only one whose other end is a place on the timeline.
    if (!drag_.moved || view_.width <= 0) return false;
    switch (drag_.kind) {
        case Drag::Kind::Range:
        case Drag::Kind::Move:
        case Drag::Kind::TrimStart:
        case Drag::Kind::TrimEnd:
        case Drag::Kind::Loop:
        case Drag::Kind::Swipe: break;
        default: return false;
    }
    const auto step = [](double past) { return std::min(past, kEdgeReachPx) * kEdgeGain; };
    // The window's own edge is the lanes' right edge, so the pointer cannot
    // go past it: the last pixels count as past. The other sides have room.
    const double right = view_.width - kEdgeMarginPx;
    double dx = 0, dy = 0;
    if (x < 0) dx = -step(-x);
    else if (x > right) dx = step(x - right);
    if (y < 0) dy = -step(-y);
    else if (y > view_.height) dy = step(y - view_.height);
    if (drag_.kind != Drag::Kind::Range && drag_.kind != Drag::Kind::Move) dy = 0;
    if (dx == 0 && dy == 0) return false;
    const double was_x = view_.scroll, was_y = view_.scroll_y;
    set_scroll(ViewCause::DragEdge, view_.scroll + dx * view_.fpp);
    set_scroll_y(ViewCause::DragEdge, view_.scroll_y + dy);
    clamp_scroll(ViewCause::DragEdge);
    if (view_.scroll == was_x && view_.scroll_y == was_y) return false;
    move(x, y);
    return true;
}

void EditController::note_transport(bool rolling, model::Frames playhead) {
    nav_.rolling = rolling;
    nav_.playhead = playhead;
    if (!rolling) nav_.follow_hold = 0;
}

void EditController::set_zoom_anchor(ZoomAnchor a) { nav_.zoom_anchor = a; }

const std::vector<ViewLogEntry>& EditController::view_log() const { return nav_.log; }

void EditController::clear_view_log() { nav_.log.clear(); }

}  // namespace sonora::ui
