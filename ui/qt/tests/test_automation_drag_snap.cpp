// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0364 through the controller: a lane opens on a +-6 dB window around its
// value at the insertion point, a breakpoint dragged in it snaps to 0.5 dB
// (1 dB in a wider window), Ctrl leaves the value free, a point outside the
// window is never taken, and the scale commands and the wheel change the
// window and nothing in the session.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "timeline_document.h"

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

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

const AutomationLane* lane_of(const TimelineDocument& doc, int track, AutomationParam p) {
    return doc.snapshot().edit->tracks[static_cast<std::size_t>(track)]->lane(p);
}

bool seed(ModelDocument& doc, AutomationParam p, std::vector<AutomationPoint> pts) {
    EditAutomation op;
    op.track = doc.snapshot().edit->tracks[0]->id;
    op.param = p;
    op.from = 0;
    op.to = kMaxInteger;
    op.points = std::move(pts);
    std::string why;
    return doc.submit(op, why);
}

// One click with the Smart Tool at `value` on lane `lane` of track 0, as the
// scale of that lane maps it; the value the lane then holds at `at`.
bool click(EditController& ctl, int lane, Frames at, float value, float& out) {
    std::string why;
    const ViewState& v = ctl.view();
    const double x = static_cast<double>(at) / v.fpp;
    const double y = v.autolane_y(0, lane, ctl.lane_scale(0, lane).position(value));
    if (!ctl.press(x, y, why)) return false;
    ctl.move(x, y);
    if (!ctl.release(x, y, why)) return false;
    const AutomationLane* l = lane_of(ctl.document(), 0, lane_param(lane));
    if (l == nullptr) return false;
    for (const AutomationPoint& p : l->points) {
        if (p.at == at) out = p.value;
    }
    return true;
}

int test_default_window_and_snap() {
    ModelDocument doc(make_empty_session(1, kRate));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    std::string why;
    OK(ctl.toggle_autolanes(0, why));
    const LaneScale s = ctl.lane_scale(0, 0);
    OK(s.span == LaneSpan::Db6 && near(s.centre, 0.0f));

    float got = 99.0f;
    OK(click(ctl, 0, 100000, -3.0f, got) && near(got, -3.0f));
    OK(click(ctl, 0, 200000, -2.3f, got) && near(got, -2.5f));   // 0.5 dB step
    OK(click(ctl, 0, 250000, 1.74f, got) && near(got, 1.5f));
    const uint64_t r = doc.snapshot().revision;
    OK(click(ctl, 0, 300000, -4.0f, got) && near(got, -4.0f));
    OK(doc.snapshot().revision == r + 1);                        // one undo step per click
    OK(doc.undo(why));

    // Ctrl: the raw value, within what a pixel can say.
    ctl.set_free_values(true);
    OK(click(ctl, 0, 350000, -2.37f, got));
    OK(std::fabs(got - (-2.37f)) < 0.2f && std::fabs(got - std::round(got * 2) / 2) > 1e-3f);
    ctl.set_free_values(false);

    // A wider window snaps to whole dB.
    std::string w;
    OK(ctl.set_lane_span(0, 0, LaneSpan::Db24, w));
    OK(click(ctl, 0, 400000, -7.3f, got) && near(got, -7.0f));
    return 0;
}

int test_point_outside_the_window_is_not_taken() {
    ModelDocument doc(make_empty_session(1, kRate));
    OK(seed(doc, AutomationParam::Volume, {{100000, 0.0f}, {200000, 9.0f}}));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    std::string why;
    OK(ctl.toggle_autolanes(0, why));
    const ViewState& v = ctl.view();
    const LaneScale s = ctl.lane_scale(0, 0);
    OK(s.outside(9.0f) == 1);
    // Pressing at the top edge, a few pixels from the pinned point, does not
    // pick it: a new breakpoint is made and the 9 dB one stays.
    const double x = 204000.0 / v.fpp;
    const double y = v.autolane_y(0, 0, 1.0f);
    OK(ctl.press(x, y, why));
    OK(ctl.drag().point == -1);
    ctl.move(x, y + 8);
    OK(ctl.release(x, y + 8, why));
    const AutomationLane* l = lane_of(doc, 0, AutomationParam::Volume);
    bool kept = false;
    for (const AutomationPoint& p : l->points) kept = kept || (p.at == 200000 && p.value == 9.0f);
    OK(kept);
    return 0;
}

int test_window_opens_on_the_value_at_the_cursor() {
    ModelDocument doc(make_empty_session(1, kRate));
    OK(seed(doc, AutomationParam::Volume, {{0, -9.4f}, {500000, -9.4f}}));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    std::string why;
    OK(ctl.toggle_autolanes(0, why));
    OK(near(ctl.lane_scale(0, 0).centre, -9.0f));
    // The window stays where it opened when the cursor moves.
    ctl.set_insertion(400000);
    OK(near(ctl.lane_scale(0, 0).centre, -9.0f));
    // A new session forgets it.
    ctl.document_replaced();
    OK(ctl.view().lane_scales.empty());
    return 0;
}

int test_zoom_fit_and_wheel() {
    ModelDocument doc(make_empty_session(1, kRate));
    OK(seed(doc, AutomationParam::Volume, {{0, -10.0f}, {100000, -2.0f}}));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    std::string why;
    // No lane shown: refused, loudly.
    OK(!ctl.zoom_lane(1, why) && !why.empty());
    OK(ctl.toggle_autolanes(0, why));
    why.clear();
    const uint64_t r = doc.snapshot().revision;
    OK(ctl.zoom_lane(1, why));
    OK(ctl.lane_scale(0, 0).span == LaneSpan::Db3);
    OK(ctl.zoom_lane(-1, why) && ctl.zoom_lane(-1, why));
    OK(ctl.lane_scale(0, 0).span == LaneSpan::Db12);
    OK(ctl.fit_lane(why));
    OK(ctl.lane_scale(0, 0).span == LaneSpan::Fit);
    OK(near(ctl.lane_scale(0, 0).centre, -6.0f) && near(ctl.lane_scale(0, 0).half_span(), 5.0f));
    OK(doc.snapshot().revision == r);  // a view change, not an edit

    // The wheel over the lane: Alt zooms, Shift moves the centre, neither
    // leaves the wheel to the caller.
    const ViewState& v = ctl.view();
    const double x = 50000.0 / v.fpp;
    const double y = v.autolane_y(0, 0, 0.5f);
    OK(!ctl.lane_wheel(x, y, 0, 40, false, false));
    OK(ctl.lane_wheel(x, y, 0, 40, true, false));
    OK(ctl.lane_scale(0, 0).span == LaneSpan::Db3 && ctl.lane_scale(0, 0).half_span() < 5.0f);
    const float c0 = ctl.lane_scale(0, 0).centre;
    OK(ctl.lane_wheel(x, y, 0, 40, false, true));
    OK(near(ctl.lane_scale(0, 0).centre, c0 + 1.0f));
    OK(!ctl.lane_wheel(x, v.y_of_track(0) + 4, 0, 40, true, false));  // over the track row
    // Shift on a window that cannot scroll is left to the timeline.
    OK(ctl.set_lane_span(0, 0, LaneSpan::Full, why));
    OK(!ctl.lane_wheel(x, y, 0, 40, false, true));
    OK(ctl.lane_wheel(x, y, 0, 40, true, false));  // Alt still zooms Full
    OK(doc.snapshot().revision == r);
    return 0;
}

int test_scales_of_deleted_tracks_are_dropped() {
    ModelDocument doc(make_empty_session(2, kRate));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    std::string why;
    OK(ctl.toggle_autolanes(0, why) && ctl.toggle_autolanes(1, why));
    OK(ctl.view().lane_scales.size() == 2 * kLaneCount);
    OK(ctl.delete_tracks(1, 1, why));
    OK(ctl.view().lane_scales.size() == kLaneCount);
    return 0;
}

int test_pan_whole_range_snaps_to_one_percent() {
    ModelDocument doc(make_empty_session(1, kRate));
    EditController ctl(doc);
    ctl.set_viewport(1000, 600);
    std::string why;
    OK(ctl.toggle_autolanes(0, why));
    OK(ctl.lane_scale(0, 1).span == LaneSpan::Pan100);
    float got = 9.0f;
    OK(click(ctl, 1, 100000, 0.237f, got));
    OK(near(got, std::round(got * 100.0f) / 100.0f, 1e-4f));
    return 0;
}

}  // namespace

int main() {
    if (test_default_window_and_snap() != 0) return 1;
    if (test_point_outside_the_window_is_not_taken() != 0) return 1;
    if (test_window_opens_on_the_value_at_the_cursor() != 0) return 1;
    if (test_zoom_fit_and_wheel() != 0) return 1;
    if (test_scales_of_deleted_tracks_are_dropped() != 0) return 1;
    if (test_pan_whole_range_snaps_to_one_percent() != 0) return 1;
    std::printf("automation drag snap: %d checks passed\n", checks);
    return 0;
}
