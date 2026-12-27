// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reaching along the timeline: Shift-click extends the selection, a drag held
// past the edge scrolls, and the Zoomer, sent through SessionModel as the
// window sends it, zooms instead of selecting.
#include <QGuiApplication>
#include <cmath>

#include "multi_clip_rig.h"
#include "peak_source.h"
#include "session_model.h"

namespace {

constexpr Frames kOut = 4 * kBar + kBar / 2;   // past clip 11

// The upper half of a track, where the Smart Tool selects time.
double upper(const Rig& r, int row) {
    return r.c.view().y_of_track(row) + r.c.view().track_height * 0.35;
}

bool click_time(Rig& r, Frames at, int row, bool shift) {
    r.keys(false, shift);
    const bool ok = r.c.press(r.x(at), upper(r, row), r.why) &&
                    r.c.release(r.x(at), upper(r, row), r.why);
    r.keys(false, false);
    return ok;
}

bool close_to(Frames a, Frames b, const Rig& r) {
    return std::abs(static_cast<double>(a - b)) <= r.c.view().fpp;
}

int test_shift_click_extends_from_the_cursor_and_the_range() {
    for (const Tool tool : {Tool::Smart, Tool::Select}) {
        Rig r(tool);
        CHECK(click_time(r, kIn10, 0, false));
        const Frames from = r.c.selection().insertion;
        CHECK(click_time(r, kIn11, 0, true));
        CHECK(r.c.selection().start == from && close_to(r.c.selection().end, kIn11, r));
        CHECK(r.c.selection().region == kNoId);
        // Further out, then back in: the start holds and the end follows.
        CHECK(click_time(r, 5 * kBar, 0, true));
        CHECK(r.c.selection().start == from && close_to(r.c.selection().end, 5 * kBar, r));
        CHECK(click_time(r, kOut, 0, true));
        CHECK(r.c.selection().start == from && close_to(r.c.selection().end, kOut, r));
        // Before it: the end holds.
        const Frames to = r.c.selection().end;
        CHECK(click_time(r, kBar / 2, 0, true));
        CHECK(close_to(r.c.selection().start, kBar / 2, r) && r.c.selection().end == to);
        CHECK(r.depth() == 0);
        // Without Shift a click starts again.
        CHECK(click_time(r, 2 * kBar + kBar / 2, 0, false) && !r.c.selection().has_range());
    }
    return 0;
}

int test_shift_click_on_another_track_takes_the_tracks_between() {
    Rig r(Tool::Select);
    CHECK(click_time(r, kIn10, 2, false));
    CHECK(click_time(r, 3 * kBar, 0, true));
    CHECK((r.c.selected_tracks() == std::vector<int>{0, 1, 2}) && r.c.selection().has_range());
    // On a track of a picked set the set stays as it was.
    r.c.select_range(0, kBar, 2 * kBar, 1);
    r.c.click_track(3, false, true);
    CHECK(click_time(r, 4 * kBar, 3, true));
    CHECK((r.c.selected_tracks() == std::vector<int>{0, 3}));
    CHECK(r.c.selection().start == kBar && close_to(r.c.selection().end, 4 * kBar, r));
    return 0;
}

int test_a_drag_held_past_the_edge_scrolls_and_selects_on() {
    Rig r(Tool::Select);
    r.c.zoom_by(0.25, 0);
    const double y = upper(r, 0), edge = r.c.view().width;
    CHECK(r.c.press(200, y, r.why));
    const Frames from = r.c.selection().insertion;
    CHECK(!r.c.edge_scroll(edge - 1, y));   // not a drag yet
    r.c.move(edge - 1, y);
    const double before = r.c.view().scroll;
    Frames end = r.c.drag().end;
    for (int tick = 0; tick < 50; ++tick) {
        CHECK(r.c.edge_scroll(edge - 1, y));
        CHECK(r.c.drag().end > end);
        end = r.c.drag().end;
    }
    CHECK(r.c.view().scroll > before);
    r.c.move(edge / 2, y);
    CHECK(!r.c.edge_scroll(edge / 2, y));   // back inside it holds still
    r.c.move(-40, y);
    while (r.c.edge_scroll(-40, y)) {}      // to the session start and no further
    CHECK(r.c.view().scroll == 0.0);
    CHECK(r.c.release(-40, y, r.why));
    CHECK(r.c.selection().start == 0 && r.c.selection().end == from);
    CHECK(!r.c.edge_scroll(edge - 1, y));   // the button is up
    return 0;
}

int test_a_clip_dragged_past_the_edge_travels_with_the_view() {
    Rig r;
    r.c.zoom_by(0.5, 0);
    const double y = r.y(0), edge = r.c.view().width;
    CHECK(r.c.press(r.x(kIn10), y, r.why));
    r.c.move(edge - 1, y);
    const Frames shown = r.c.drag().start;
    for (int tick = 0; tick < 50; ++tick) CHECK(r.c.edge_scroll(edge - 1, y));
    const Frames held = r.c.drag().start;
    CHECK(held > shown);
    CHECK(r.c.release(edge - 1, y, r.why));
    CHECK(r.at(0, 10, held) && r.depth() == 1);
    return 0;
}

int test_the_zoomer_zooms_through_the_window_model() {
    ModelDocument doc(rig_session());
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    EditController& c = session.controller();
    session.setViewport(1000, 200);   // shorter than the lanes, so they scroll
    c.set_tool(Tool::Zoomer);
    c.scroll_by(0, 50);
    const double lanes = c.view().scroll_y, fpp = c.view().fpp;
    CHECK(lanes > 0.0);
    const Frames left = c.view().frame_at(300), right = c.view().frame_at(500);
    session.press(500, 20);           // right to left, and slanting
    session.drag(400, 60);
    CHECK(!c.selection().has_range());
    session.release(300, 90);
    CHECK(std::abs(c.view().fpp - fpp / 5) < fpp / 100);
    CHECK(close_to(c.view().frame_at(0), left, Rig()) && close_to(c.view().frame_at(1000), right, Rig()));
    CHECK(c.view().scroll_y == lanes);
    CHECK(!c.selection().has_range() && c.drag().kind == Drag::Kind::None);

    // A click zooms in, the second of a double click too, Alt-click out.
    const double boxed = c.view().fpp;
    session.press(500, 20);
    session.release(500, 20);
    session.doubleClick(500, 20);
    session.release(500, 20);
    CHECK(std::abs(c.view().fpp - boxed / 4) < boxed / 100);
    session.setPointerModifiers(false, true, false);
    session.press(500, 20);
    session.release(500, 20);
    CHECK(std::abs(c.view().fpp - boxed / 2) < boxed / 100);
    CHECK(doc.history().undo_depth() == 0);
    return 0;
}

int test_the_scrubber_says_it_is_not_here() {
    ModelDocument doc(rig_session());
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    CHECK(local.implemented("tool.zoom") && !local.implemented("tool.scrub"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    int failed = 0;
    failed += test_shift_click_extends_from_the_cursor_and_the_range();
    failed += test_shift_click_on_another_track_takes_the_tracks_between();
    failed += test_a_drag_held_past_the_edge_scrolls_and_selects_on();
    failed += test_a_clip_dragged_past_the_edge_travels_with_the_view();
    failed += test_the_zoomer_zooms_through_the_window_model();
    failed += test_the_scrubber_says_it_is_not_here();
    if (failed != 0) return 1;
    std::printf("test_timeline_reach: ok\n");
    return 0;
}
