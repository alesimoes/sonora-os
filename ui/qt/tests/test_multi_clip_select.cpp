// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shift- or Ctrl-click picks several clips with the Grabber (Time, Object)
// and the Smart Tool; dragging one carries them all, in time and across
// tracks, as one undo step. The one-clip Ctrl and Shift drags are unchanged.
#include "multi_clip_rig.h"

namespace {

int test_shift_and_ctrl_click_add_and_remove_on_any_track() {
    const std::pair<Tool, GrabMode> tools[] = {{Tool::Smart, GrabMode::Time},
                                               {Tool::Grab, GrabMode::Time},
                                               {Tool::Grab, GrabMode::Object}};
    for (const auto& [tool, mode] : tools) {
        Rig r(tool, mode);
        CHECK(r.click(kIn10, 0));
        CHECK(r.picks() == std::vector<Id>{10});
        CHECK(r.click(kIn11, 0, false, true));   // same track, Shift
        CHECK((r.picks() == std::vector<Id>{10, 11}));
        CHECK(r.click(kIn20, 1, true, false));   // another track, Ctrl
        CHECK((r.picks() == std::vector<Id>{10, 11, 20}));
        CHECK(r.click(kIn11, 0, true, false));   // again takes it out
        CHECK((r.picks() == std::vector<Id>{10, 20}));
        CHECK(r.c.selection().has_object(10) && r.c.selection().has_object(20));
        // A plain click picks one and drops the others.
        CHECK(r.click(kIn20, 1));
        CHECK(r.picks() == std::vector<Id>{20});
        // Taking out the last one leaves nothing picked.
        CHECK(r.click(kIn20, 1, false, true));
        CHECK(r.picks().empty() && r.c.selection().region == kNoId);
        CHECK(r.depth() == 0);
    }
    return 0;
}

int test_another_selection_or_tool_drops_the_picks() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    r.c.set_tool(Tool::Grab);
    CHECK((r.picks() == std::vector<Id>{10, 20}));
    r.c.set_tool(Tool::Select);
    CHECK(r.c.selection().objects.empty());
    r.c.set_tool(Tool::Smart);
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    r.c.select_range(2, 0, kBar);
    CHECK(r.c.selection().objects.empty());
    return 0;
}

int test_dragging_a_picked_clip_moves_them_all_in_time() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.drag(kIn10, 0, kIn10 + kBar / 2, 0));
    CHECK(r.depth() == 1);
    const Frames moved = r.on(0)[0].position;
    CHECK(moved > kBar + kBar / 4);
    CHECK(r.on(1)[0].position == moved);
    CHECK(r.at(0, 11, 3 * kBar));   // not picked: stays
    CHECK((r.picks() == std::vector<Id>{10, 20}));
    CHECK(r.c.undo(r.why));
    CHECK(r.at(0, 10, kBar) && r.at(1, 20, kBar));
    return 0;
}

int test_dragging_picks_to_other_tracks_moves_or_copies_them() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.drag(kIn10, 0, kIn10, 1));   // straight down one row
    CHECK(r.depth() == 1);
    CHECK(r.at(1, 10, kBar) && r.at(2, 20, kBar));
    CHECK(r.on(0).size() == 1 && r.on(1).size() == 1);
    CHECK(r.at(2, 30, 2 * kBar + kBar / 4));   // beside, not under
    CHECK(r.c.selection().objects.size() == 2);
    CHECK(r.c.undo(r.why));
    CHECK(r.at(0, 10, kBar) && r.at(1, 20, kBar) && r.on(2).size() == 1);
    // Ctrl-drag of a picked clip copies them all.
    Rig c;
    CHECK(c.click(kIn10, 0) && c.click(kIn20, 1, false, true));
    CHECK(c.drag(kIn10, 0, kIn10, 1, true));
    CHECK(c.depth() == 1);
    CHECK(c.at(0, 10, kBar) && c.at(1, 10, kBar) && c.at(2, 20, kBar));
    CHECK(c.on(1).size() == 1);   // the copy of 10 overwrote 20
    return 0;
}

int test_picks_with_no_valid_target_move_nothing() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(!r.drag(kIn20, 1, kIn20, 0));   // 10 has no track above
    CHECK(r.why.find("no visible track") != std::string::npos);
    CHECK(r.depth() == 0 && r.at(0, 10, kBar) && r.at(1, 20, kBar));
    r.c.set_mode(EditMode::Shuffle);
    CHECK(!r.drag(kIn10, 0, kIn10 + kBar, 0));
    CHECK(r.why.find("Slip and Grid") != std::string::npos && r.depth() == 0);
    CHECK(r.click(kIn10, 0) && r.picks() == std::vector<Id>{10});   // a click still works
    return 0;
}

int test_ctrl_and_shift_drags_of_an_unpicked_clip_keep_their_meaning() {
    Rig r;
    CHECK(r.click(kIn11, 0));
    CHECK(r.drag(kIn10, 0, kIn10, 2, true));   // Ctrl: copy that clip alone
    CHECK(r.depth() == 1);
    CHECK(r.at(0, 10, kBar) && r.at(2, 10, kBar) && !r.at(2, 11, 3 * kBar));
    Rig s;
    CHECK(s.click(kIn11, 0));
    CHECK(s.drag(kIn10, 0, kIn10 + kBar, 2, false, true));   // Shift: keeps the time
    CHECK(s.at(2, 10, kBar) && s.at(0, 11, 3 * kBar));
    return 0;
}

int test_a_picked_group_moves_whole_and_stays_grouped() {
    Rig r;
    r.c.select_region(20);
    CHECK(r.c.loop_clip(1, r.why));
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.c.selection().objects.size() == 3);
    CHECK(r.drag(kIn10, 0, kIn10, 1));
    const std::vector<Region> rs = r.on(2);
    CHECK(r.at(1, 10, kBar) && r.at(2, 20, kBar) && r.at(2, 20, 2 * kBar));
    CHECK(rs[0].clip_group != 0 && rs[0].clip_group == rs[1].clip_group);
    return 0;
}

// A modifier-click that picks nothing (a trim, fade or select zone of the
// Smart Tool) leaves the picks as they were.
int test_modifier_click_outside_the_body_keeps_the_picks() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn11, 0, false, true));
    const double top = r.c.view().y_of_track(1), h = r.c.view().track_height;
    const std::pair<double, double> zones[] = {
        {r.x(kIn20), top + h * 0.35},          // select
        {r.x(kBar) + 3, top + h * 0.75},       // trim start
        {r.x(2 * kBar) - 3, top + h * 0.75},   // trim end
        {r.x(kBar) + 3, top + 4}};             // fade in
    for (const auto& [px, py] : zones) {
        for (const bool ctrl : {false, true}) {
            r.keys(ctrl, !ctrl);
            CHECK(r.c.press(px, py, r.why));
            CHECK(r.c.release(px, py, r.why));
            r.keys(false, false);
            CHECK((r.picks() == std::vector<Id>{10, 11}));
            CHECK(r.c.selection().has_object(10) && r.c.selection().has_object(11));
        }
    }
    CHECK(r.depth() == 0);
    return 0;
}

// A drag that left the click slop is a drag, whatever it ended up changing.
int test_a_sideways_shift_drag_never_picks() {
    Rig r;
    CHECK(r.click(kIn11, 0));
    CHECK(r.drag(kIn10, 0, kIn10 + kBar / 2, 0, false, true));   // Shift holds the time
    CHECK(r.at(0, 10, kBar) && r.depth() == 0);
    CHECK(r.picks() == std::vector<Id>{10});
    return 0;
}

// A hand that slips a few pixels down its own row is still clicking.
int test_a_click_that_wobbles_down_its_row_still_toggles() {
    for (const bool ctrl : {false, true}) {
        Rig r;
        CHECK(r.click(kIn11, 0));
        r.keys(ctrl, !ctrl);
        CHECK(r.c.press(r.x(kIn10), r.y(0), r.why));
        r.c.move(r.x(kIn10), r.y(0) + 6);
        CHECK(r.c.release(r.x(kIn10), r.y(0) + 6, r.why));
        r.keys(false, false);
        CHECK((r.picks() == std::vector<Id>{10, 11}));
        CHECK(r.depth() == 0);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_shift_and_ctrl_click_add_and_remove_on_any_track();
    failed += test_another_selection_or_tool_drops_the_picks();
    failed += test_dragging_a_picked_clip_moves_them_all_in_time();
    failed += test_dragging_picks_to_other_tracks_moves_or_copies_them();
    failed += test_picks_with_no_valid_target_move_nothing();
    failed += test_ctrl_and_shift_drags_of_an_unpicked_clip_keep_their_meaning();
    failed += test_a_picked_group_moves_whole_and_stays_grouped();
    failed += test_modifier_click_outside_the_body_keeps_the_picks();
    failed += test_a_sideways_shift_drag_never_picks();
    failed += test_a_click_that_wobbles_down_its_row_still_toggles();
    if (failed != 0) return 1;
    std::printf("test_multi_clip_select: ok\n");
    return 0;
}
