// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0364 §5, without a window: while a breakpoint drag or a Pencil stroke is
// live, the lane being edited is left out of the content scene and drawn alone
// in the drag layer, and the gridlines, the edge tick and the read-out are in
// it. The decision that a pointer move redraws that layer only is
// same_lane_drag().
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "peak_source.h"
#include "theme.h"
#include "timeline_document.h"
#include "timeline_scene.h"
#include "timeline_scene_autolane.h"

using namespace sonora::ui;
using namespace sonora::ui::model;

namespace {

int checks = 0;
#define OK(cond)                                                                 \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
        ++checks;                                                                \
    } while (0)

constexpr uint32_t kRate = 48000;

class Silent final : public PeakSource {
public:
    void peaks(Id, uint16_t, Frames, double, int count, PeakPair* out) const override {
        for (int i = 0; i < count; ++i) out[i] = {0.0f, 0.0f};
    }
};

int count_colour(const Scene& s, uint32_t argb) {
    int n = 0;
    for (const SceneRect& r : s.rects) n += r.argb == argb;
    return n;
}

int test_dragged_lane_is_drawn_apart() {
    ModelDocument doc(make_empty_session(2, kRate));
    EditAutomation op;
    op.track = doc.snapshot().edit->tracks[0]->id;
    op.param = AutomationParam::Volume;
    op.from = 0;
    op.to = kMaxInteger;
    op.points = {{0, -3.0f}, {96000, -3.0f}, {192000, -5.0f}};
    std::string why;
    OK(doc.submit(op, why));

    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    OK(ctl.toggle_autolanes(0, why));
    const ViewState& v = ctl.view();
    const Silent peaks;
    Scene all, content, lane;
    const auto build = [&]() {
        build_timeline_scene(doc.snapshot(), v, ctl.selection(), ctl.drag(), false,
                             GridValue::Beat, peaks, all);
        build_timeline_scene(doc.snapshot(), v, ctl.selection(), ctl.drag(), false,
                             GridValue::Beat, peaks, content, {}, nullptr, true);
        build_drag_lane_scene(doc.snapshot(), v, ctl.selection(), ctl.drag(), lane);
    };

    // Idle: nothing in the drag layer, the content is the whole timeline.
    build();
    OK(lane.rects.empty() && lane.labels.empty());
    OK(all.rects.size() == content.rects.size());
    OK(count_colour(content, theme::kAutomationVolume) > 10);

    // A breakpoint in the hand: the lane moves to the drag layer.
    const double x = 96000.0 / v.fpp;
    const double y = v.autolane_y(0, 0, ctl.lane_scale(0, 0).position(-3.0f));
    OK(ctl.press(x, y, why));
    ctl.move(x + 30, y + 10);
    OK(lane_drag_active(ctl.drag()));
    build();
    OK(count_colour(content, theme::kAutomationVolume) == 0);   // the curve is not in the content
    OK(count_colour(lane, theme::kAutomationVolume) > 10);      // it is in the layer
    OK(content.rects.size() < all.rects.size());
    OK(!lane.labels.empty());                                   // the read-out
    OK(count_colour(lane, theme::kAutomationGridMajor) > 0);    // the gridlines (3 dB at 56 px)
    // The same lane, drawn whole, is what the two layers add up to (colours of
    // the curve and its points).
    OK(count_colour(all, theme::kAutomationVolume) ==
       count_colour(lane, theme::kAutomationVolume));

    // Moving the pointer inside the drag changes the lane preview only.
    const Drag before = ctl.drag();
    ctl.move(x + 60, y + 20);
    OK(!same_lane_drag(before, ctl.drag()));
    OK(same_lane_drag(ctl.drag(), ctl.drag()));

    // Release: the layer empties, the lane is back in the content.
    OK(ctl.release(x + 60, y + 20, why));
    OK(!lane_drag_active(ctl.drag()));
    OK(!same_lane_drag(before, ctl.drag()));
    build();
    OK(lane.rects.empty());
    OK(content.rects.size() == all.rects.size());
    OK(count_colour(content, theme::kAutomationVolume) > 10);
    return 0;
}

int test_other_drags_are_not_lane_drags() {
    Drag d;
    OK(!lane_drag_active(d));
    d.kind = Drag::Kind::Range;
    d.track = 0;
    d.autolane = 0;
    OK(!lane_drag_active(d));  // a range on a lane is drawn by the content
    d.kind = Drag::Kind::Stroke;
    OK(lane_drag_active(d));
    Drag e = d;
    e.stroke.push_back({1, 0.0f});
    OK(!same_lane_drag(d, e));  // a Pencil stroke grows with every move
    return 0;
}

// SessionModel::sync's decision, as a sequence: press and release rebuild the
// content, a move rebuilds the drag layer alone, and anything else mid-drag
// (an undo, a scroll: the content is dirty already) leaves no stale lane.
int test_layer_steps() {
    Drag none;
    Drag press;
    press.kind = Drag::Kind::Point;
    press.track = 0;
    press.autolane = 0;
    Drag moved = press;
    moved.moved = true;
    moved.at_point = {100, -3.0f};
    Drag moved_more = moved;
    moved_more.at_point = {100, -4.0f};
    OK(drag_layer_step(none, press, false) == DragLayerStep::Content);       // press
    OK(drag_layer_step(press, moved, false) == DragLayerStep::Lane);         // first move
    OK(drag_layer_step(moved, moved_more, true) == DragLayerStep::Lane);     // later moves
    OK(drag_layer_step(moved, moved_more, false) == DragLayerStep::Lane);
    OK(drag_layer_step(moved, moved, true) == DragLayerStep::None);          // nothing moved
    OK(drag_layer_step(moved_more, none, false) == DragLayerStep::Content);  // release
    Drag other_lane = moved;
    other_lane.autolane = 1;
    OK(drag_layer_step(moved, other_lane, false) == DragLayerStep::Content);
    Drag range;
    range.kind = Drag::Kind::Range;
    range.track = 0;
    range.autolane = 0;
    OK(drag_layer_step(none, range, false) == DragLayerStep::Content);       // other drags
    return 0;
}

int test_edge_tick_and_grid_labels() {
    ModelDocument doc(make_empty_session(1, kRate));
    EditAutomation op;
    op.track = doc.snapshot().edit->tracks[0]->id;
    op.param = AutomationParam::Volume;
    op.from = 0;
    op.to = kMaxInteger;
    op.points = {{0, 0.0f}, {96000, 10.0f}};  // 10 dB is above a +-6 window
    std::string why;
    OK(doc.submit(op, why));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    OK(ctl.toggle_autolanes(0, why));
    const Silent peaks;
    Scene scene;
    build_timeline_scene(doc.snapshot(), ctl.view(), ctl.selection(), ctl.drag(), false,
                         GridValue::Beat, peaks, scene);
    // Four lines at 3 dB or finer is the window's grid; its majors are labelled.
    OK(count_colour(scene, theme::kAutomationGridMajor) > 0);
    OK(!scene.labels.empty());
    // The edge tick: a 10x2 rectangle in the lane colour above the pinned point.
    int ticks = 0;
    for (const SceneRect& r : scene.rects) {
        ticks += r.argb == theme::kAutomationVolume && r.w == 10.0f && r.h == 2.0f;
    }
    OK(ticks == 1);
    // Full has no gridlines: the taper has no even step.
    std::string w;
    OK(ctl.set_lane_span(0, 0, LaneSpan::Full, w));
    OK(ctl.set_lane_span(0, 2, LaneSpan::Full, w));  // the Trim lane has its own window
    build_timeline_scene(doc.snapshot(), ctl.view(), ctl.selection(), ctl.drag(), false,
                         GridValue::Beat, peaks, scene);
    OK(count_colour(scene, theme::kAutomationGridMinor) == 0 &&
       count_colour(scene, theme::kAutomationGridMajor) == 0);
    return 0;
}

}  // namespace

int main() {
    if (test_dragged_lane_is_drawn_apart() != 0) return 1;
    if (test_other_drags_are_not_lane_drags() != 0) return 1;
    if (test_layer_steps() != 0) return 1;
    if (test_edge_tick_and_grid_labels() != 0) return 1;
    std::printf("timeline drag layer: %d checks passed\n", checks);
    return 0;
}
