// SPDX-License-Identifier: GPL-3.0-or-later
//
// One automation lane of the timeline scene: curve, breakpoints, range and
// the value of the breakpoint in the hand. Split out of timeline_scene.cpp.
#include "timeline_scene_autolane.h"

#include <algorithm>
#include <cmath>

#include "automation_edit.h"
#include "fader_taper.h"
#include "lane_scale.h"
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


// The lane's gridlines under its curve (ADR-0364): a line at each step, the
// majors lighter with their value, and the 0 dB (pan centre) line stronger.
// Full has none: its taper has no even step.
void draw_lane_grid(const LaneScale& scale, AutomationParam p, int i, int l, const ViewState& v,
                    Scene& out) {
    const double inner = v.autolane_height - 2 * kAutolaneInset;
    bool zero_drawn = false;
    for (const LaneGridline& g : scale.gridlines(static_cast<float>(inner))) {
        zero_drawn = zero_drawn || g.value == 0.0f;
        const double y = std::floor(v.autolane_y(i, l, g.position));
        add(out.rects, 0, y, v.width, 1,
            g.value == 0.0f ? theme::kAutomationUnity
                            : g.major ? theme::kAutomationGridMajor : theme::kAutomationGridMinor);
        if (g.major && g.value != 0.0f) {
            out.labels.push_back({3.0f, static_cast<float>(y - 6), 60.0f,
                                  lane_value_text(p, g.value), theme::kTextTertiary,
                                  theme::kTextCaption});
        }
    }
    // The 0 dB (centre) line, when the window holds it and the grid did not
    // draw it: Full has no grid, and a step can miss 0 when the window is off-centre.
    if (!zero_drawn && scale.outside(0.0f) == 0) {
        add(out.rects, 0, std::floor(v.autolane_y(i, l, scale.position(0.0f))), v.width, 1,
            scale.is_full() ? theme::kAutomationGuide : theme::kAutomationUnity);
    }
}
// The volume lane's 0 dB line: solid at 40 % of the lane's colour, and over
// it the base, dashed, with the fader it stands for at the lane's left edge.
void draw_base_line(const LaneScale& scale, const TrackMix* mix, uint32_t colour, double top,
                    int i, int l, const ViewState& v, Scene& out) {
    const double y = v.autolane_y(i, l, scale.position(0.0f));
    add(out.rects, 0, y - 0.5, v.width, 1.0, (colour & 0x00ffffffu) | 0x66000000u);
    for (double px = 0; px < v.width; px += 12) add(out.rects, px, y - 0.5, 6, 1.0, colour);
    const float fader = mix != nullptr ? mix->gain_db : 0.0f;
    const double ly = std::clamp(y - 14, top + 1, top + v.autolane_height - 14);
    out.labels.push_back({4.0f, static_cast<float>(ly), 110.0f,
                          "base " + gain_text(fader) + " dB", theme::kTextSecondary,
                          theme::kTextCaption});
}
}  // namespace

// One lane of automation: the curve the engine plays (lane_value_at, one
// column a pixel), its breakpoints, the range selected on it and the value
// of the breakpoint in the hand. A lane with no breakpoint draws what plays,
// no offset or the static pan, as a dashed line: a flat line drawn solid
// would look like automation that is not there. The volume lane is an
// offset on the fader (ADR-0373): its 0 dB centre line, faint, and the
// dashed base line labelled with the fader say what the offsets ride on.
void draw_autolane(const Snapshot& s, const TrackEdit& t, int i, int l, const ViewState& v,
                   const Selection& sel, const Drag& drag, Scene& out) {
    const AutomationParam p = lane_param(l);
    const double top = v.y_of_autolane(i, l);
    const TrackMix* mix = s.mix.find(t.id);
    const bool off = mix != nullptr && mix->automation == AutomationMode::Off;
    const uint32_t colour = off                         ? theme::kTextTertiary
                            : p == AutomationParam::Volume ? theme::kAutomationVolume
                                                           : theme::kAutomationPan;
    const double h = v.autolane_height;

    const LaneScale scale = v.lane_scale(t.id, l);
    draw_lane_grid(scale, p, i, l, v, out);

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
    const float fallback = mix == nullptr || p == AutomationParam::Volume ? 0.0f : mix->pan;
    if (p == AutomationParam::Volume) draw_base_line(scale, mix, colour, top, i, l, v, out);
    if (pts.empty()) {
        const double y = v.autolane_y(i, l, scale.position(fallback));
        for (double px = 0; px < v.width; px += 9) add(out.rects, px, y - 0.75, 5, 1.5, colour);
        return;
    }
    AutomationLane drawn;
    drawn.param = p;
    drawn.points = pts;
    double prev = -1;
    for (int px = 0; px < static_cast<int>(v.width); ++px) {
        const Frames f = static_cast<Frames>(std::llround(v.scroll + (px + 0.5) * v.fpp));
        const double y = v.autolane_y(i, l, scale.position(lane_value_at(&drawn, f, fallback)));
        const double from = prev < 0 ? y : prev;
        add(out.rects, px, std::min(from, y) - 0.75, 1.0, std::max(1.5, std::abs(y - from) + 1.5),
            colour);
        prev = y;
    }
    const bool lane_selected = sel.autolane == l && sel.track == i;
    for (std::size_t k = 0; k < pts.size(); ++k) {
        const double x = v.x_of(pts[k].at);
        if (x < -6 || x > v.width + 6) continue;
        const double y = v.autolane_y(i, l, scale.position(pts[k].value));
        const bool picked = (drag.track == i && drag.autolane == l && dragged == static_cast<int>(k)) ||
                            (lane_selected && dragged < 0 && sel.point == static_cast<int>(k));
        const double r = picked ? 4.5 : 3.5;
        if (picked) add(out.rects, x - r - 1.5, y - r - 1.5, 2 * r + 3, 2 * r + 3, theme::kAccent);
        add(out.rects, x - r, y - r, 2 * r, 2 * r, picked ? theme::kPlayhead : colour);
        // A value outside the window sits pinned to the edge, with a tick on
        // the outer side so it does not pass for one at the edge.
        if (const int side = scale.outside(pts[k].value); side != 0) {
            add(out.rects, x - 5, side > 0 ? y - r - 3 : y + r + 1, 10, 2, colour);
        }
        if (picked) {
            // The read-out stays inside the lane: above the pointer, or below it at the top.
            const double ly = std::clamp(y - 16, top + 1, top + h - 14);
            // An offset, then the level it plays on this fader (ADR-0373).
            std::string text = lane_value_text(p, pts[k].value);
            if (p == AutomationParam::Volume && mix != nullptr) {
                const float level = std::clamp(mix->gain_db + pts[k].value, kMinGainDb, kMaxGainDb);
                text += " (" + gain_text(level) + " dB)";
            }
            out.labels.push_back({static_cast<float>(x + 9), static_cast<float>(ly), 150.0f,
                                  std::move(text), theme::kText, theme::kTextCaption});
        }
    }
}

bool same_lane_drag(const Drag& a, const Drag& b) {
    if (lane_drag_active(a) != lane_drag_active(b)) return false;
    if (!lane_drag_active(a)) return true;
    return a.kind == b.kind && a.track == b.track && a.autolane == b.autolane &&
           a.point == b.point && a.moved == b.moved && a.at_point == b.at_point &&
           a.stroke.size() == b.stroke.size();
}

DragLayerStep drag_layer_step(const Drag& seen, const Drag& now, bool same_drag) {
    if (same_drag && same_lane_drag(seen, now)) return DragLayerStep::None;
    const bool within = lane_drag_active(seen) && lane_drag_active(now) && seen.kind == now.kind &&
                        seen.track == now.track && seen.autolane == now.autolane;
    return within ? DragLayerStep::Lane : DragLayerStep::Content;
}

void build_drag_lane_scene(const Snapshot& s, const ViewState& v, const Selection& sel,
                           const Drag& drag, Scene& out) {
    out.clear();
    if (!lane_drag_active(drag) || v.width <= 0 || v.height <= 0) return;
    const auto& tracks = s.edit->tracks;
    if (drag.track >= static_cast<int>(tracks.size()) || !v.autolanes_open(drag.track)) return;
    draw_autolane(s, *tracks[static_cast<std::size_t>(drag.track)], drag.track, drag.autolane, v,
                  sel, drag, out);
}

}  // namespace sonora::ui
