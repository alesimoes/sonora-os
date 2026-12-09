// SPDX-License-Identifier: GPL-3.0-or-later
//
// One automation lane of the timeline scene: curve, breakpoints, range and
// the value of the breakpoint in the hand. Split out of timeline_scene.cpp.
#include "timeline_scene_autolane.h"

#include <algorithm>
#include <cmath>

#include "automation_edit.h"
#include "theme.h"

namespace sonora::ui {

using namespace model;

namespace {

void add(std::vector<SceneRect>& out, double x, double y, double w, double h, uint32_t argb) {
    if (w <= 0 || h <= 0) return;
    out.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
                   static_cast<float>(h), argb});
}

// The points lane `l` of track `i` is drawn from: the lane's own, with the
// gesture in the hand applied, so a breakpoint is seen where the release will
// leave it before the button comes up. `dragged` is the index of the point
// in the hand, -1 for none.
std::vector<AutomationPoint> lane_points_as_drawn(const TrackEdit& t, int i, int l,
                                                  const Drag& drag, int& dragged) {
    const AutomationParam p = lane_param(l);
    const AutomationLane* lane = t.lane(p);
    std::vector<AutomationPoint> pts = lane ? lane->points : std::vector<AutomationPoint>{};
    dragged = -1;
    if (drag.track != i || drag.autolane != l) return pts;
    if (drag.kind == Drag::Kind::Point) {
        if (drag.point >= 0) {
            if (static_cast<std::size_t>(drag.point) < pts.size()) {
                pts[static_cast<std::size_t>(drag.point)] = drag.at_point;
                dragged = drag.point;
            }
        } else {
            pts.erase(std::remove_if(pts.begin(), pts.end(),
                                     [&](const AutomationPoint& q) { return q.at == drag.at_point.at; }),
                      pts.end());
            const auto at = std::lower_bound(
                pts.begin(), pts.end(), drag.at_point.at,
                [](const AutomationPoint& q, Frames f) { return q.at < f; });
            dragged = static_cast<int>(at - pts.begin());
            pts.insert(at, drag.at_point);
        }
    } else if (drag.kind == Drag::Kind::Stroke) {
        EditAutomation op;
        if (stroke_op(t.id, p, drag.stroke, op)) {
            std::vector<AutomationPoint> merged;
            for (const AutomationPoint& q : pts) {
                if (q.at < op.from) merged.push_back(q);
            }
            merged.insert(merged.end(), op.points.begin(), op.points.end());
            for (const AutomationPoint& q : pts) {
                if (q.at >= op.to) merged.push_back(q);
            }
            pts = std::move(merged);
        }
    }
    return pts;
}
}  // namespace


// One lane of automation: the curve the engine plays (lane_value_at, one
// column a pixel), its breakpoints, the range selected on it and the value
// of the breakpoint in the hand. A lane with no breakpoint draws the static
// fader or pan as a dashed line, because that is what plays: a flat line
// drawn solid would look like automation that is not there.
void draw_autolane(const Snapshot& s, const TrackEdit& t, int i, int l, const ViewState& v,
                   const Selection& sel, const Drag& drag, Scene& out) {
    const AutomationParam p = lane_param(l);
    const double top = v.y_of_autolane(i, l);
    const TrackMix* mix = s.mix.find(t.id);
    const bool off = mix != nullptr && mix->automation == AutomationMode::Off;
    const uint32_t colour = off                             ? theme::kTextTertiary
                            : p == AutomationParam::Volume     ? theme::kAutomationVolume
                            : p == AutomationParam::VolumeTrim ? theme::kAutomationTrim
                                                               : theme::kAutomationPan;
    const double h = v.autolane_height;

    const float unity = p == AutomationParam::Pan ? 0.5f : lane_position(p, 0.0f);
    add(out.rects, 0, std::floor(v.autolane_y(i, l, unity)), v.width, 1, theme::kAutomationGuide);

    Frames ra = sel.start, rb = sel.end;
    // A range covers this lane on every track from the first to the last it
    // reaches, so the operator sees each curve an edit of it will change.
    bool ranged = sel.autolane == l && sel.covers(i) && sel.has_range();
    if (drag.kind == Drag::Kind::Range && drag.autolane >= 0 && drag.moved) {
        ra = drag.start;
        rb = drag.end;
        ranged = drag.autolane == l && i >= std::min(drag.track, drag.track_end) &&
                 i <= std::max(drag.track, drag.track_end) && rb > ra;
    }
    if (ranged) {
        const double x0 = std::max(0.0, v.x_of(ra));
        const double x1 = std::min(v.width, v.x_of(rb));
        add(out.rects, x0, top, x1 - x0, h - 1, theme::kSelectionFill);
    }

    int dragged = -1;
    const std::vector<AutomationPoint> pts = lane_points_as_drawn(t, i, l, drag, dragged);
    // A trim with no lane plays 0 dB: it has no static value.
    const float fallback = mix == nullptr || p == AutomationParam::VolumeTrim ? 0.0f
                           : p == AutomationParam::Volume                    ? mix->gain_db
                                                                             : mix->pan;
    if (pts.empty()) {
        const double y = v.autolane_y(i, l, lane_position(p, fallback));
        for (double px = 0; px < v.width; px += 9) add(out.rects, px, y - 0.75, 5, 1.5, colour);
        return;
    }
    AutomationLane drawn;
    drawn.param = p;
    drawn.points = pts;
    double prev = -1;
    for (int px = 0; px < static_cast<int>(v.width); ++px) {
        const Frames f = static_cast<Frames>(std::llround(v.scroll + (px + 0.5) * v.fpp));
        const double y = v.autolane_y(i, l, lane_position(p, lane_value_at(&drawn, f, fallback)));
        const double from = prev < 0 ? y : prev;
        add(out.rects, px, std::min(from, y) - 0.75, 1.0, std::max(1.5, std::abs(y - from) + 1.5),
            colour);
        prev = y;
    }
    const bool lane_selected = sel.autolane == l && sel.track == i;
    for (std::size_t k = 0; k < pts.size(); ++k) {
        const double x = v.x_of(pts[k].at);
        if (x < -6 || x > v.width + 6) continue;
        const double y = v.autolane_y(i, l, lane_position(p, pts[k].value));
        const bool picked = (drag.track == i && drag.autolane == l && dragged == static_cast<int>(k)) ||
                            (lane_selected && dragged < 0 && sel.point == static_cast<int>(k));
        const double r = picked ? 4.5 : 3.5;
        if (picked) add(out.rects, x - r - 1.5, y - r - 1.5, 2 * r + 3, 2 * r + 3, theme::kAccent);
        add(out.rects, x - r, y - r, 2 * r, 2 * r, picked ? theme::kPlayhead : colour);
        if (picked) {
            out.labels.push_back({static_cast<float>(x + 9), static_cast<float>(y - 16), 90.0f,
                                  lane_value_text(p, pts[k].value), theme::kText,
                                  theme::kTextCaption});
        }
    }
}

}  // namespace sonora::ui
