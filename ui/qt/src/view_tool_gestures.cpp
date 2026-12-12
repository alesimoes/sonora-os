// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Zoomer and the Scrubber (ADR-0158, ADR-0219). Both move the view or
// the playhead only: no operation is submitted, so nothing enters the undo
// history and the session revision never changes.
#include <algorithm>
#include <cmath>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "sonora/edit_tools/edit_tools.h"

namespace sonora::ui {

namespace {

edit_tools::View to_tools(const ViewState& v) {
    const double row = v.track_height > 0 ? v.track_height : 1.0;
    return {v.scroll, v.fpp, v.width, v.scroll_y / row, v.height / row};
}

}  // namespace

bool EditController::view_press(double x, double y) {
    if (!is_view_tool()) return false;
    view_drag_ = ViewDrag{true, x, y, x, y};
    if (tool_ == Tool::Scrubber && locate_) {
        locate_(edit_tools::scrub_position(to_tools(view_), x, static_cast<double>(session_end())));
    }
    return true;
}

bool EditController::view_move(double x, double y, int64_t dt_us) {
    if (!is_view_tool()) return false;
    if (!view_drag_.active) return true;
    const double dx = x - view_drag_.x;
    view_drag_.x = x;
    view_drag_.y = y;
    if (tool_ != Tool::Scrubber) return true;
    if (locate_) {
        locate_(edit_tools::scrub_position(to_tools(view_), x, static_cast<double>(session_end())));
    }
    if (audition_) audition_(edit_tools::scrub_rate(dx, dt_us, view_.fpp, 1.0));
    return true;
}

bool EditController::view_release(double x, double y, bool alt) {
    if (!is_view_tool()) return false;
    const ViewDrag d = view_drag_;
    view_drag_ = ViewDrag{};
    if (!d.active) return true;
    if (tool_ == Tool::Scrubber) {
        if (audition_) audition_(0.0);
        return true;
    }
    refresh_rows();
    if (view_.width <= 0) return true;
    edit_tools::Limits lim;
    lim.session_frames = static_cast<double>(session_end());
    lim.min_fpp = edit_detail::kMinFpp;
    lim.max_fpp = std::max(edit_detail::kMinFpp, snapshot().settings.sample_rate * 60.0);
    lim.track_count = static_cast<double>(snapshot().edit->tracks.size());
    const bool click = std::hypot(x - d.x0, y - d.y0) < edit_tools::kDeadZonePx;
    const edit_tools::View next = click
        ? edit_tools::zoom_click(to_tools(view_), x, alt, lim)
        : edit_tools::zoom_rect(d.x0, d.y0, x, y, to_tools(view_), lim);
    set_scroll(ViewCause::ViewTool, next.start_frame);
    view_.fpp = next.fpp;
    set_scroll_y(ViewCause::ViewTool, next.track_top * view_.track_height);
    clamp_scroll(ViewCause::ViewTool);
    return true;
}

bool EditController::zoom_box(double& x0, double& y0, double& x1, double& y1) const {
    if (tool_ != Tool::Zoomer || !view_drag_.active) return false;
    x0 = view_drag_.x0;
    y0 = view_drag_.y0;
    x1 = view_drag_.x;
    y1 = view_drag_.y;
    return true;
}

}  // namespace sonora::ui
