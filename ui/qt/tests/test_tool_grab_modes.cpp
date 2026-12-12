// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Grabber's Separation and Object drags (ADR-0376): cut out or carry a
// range as one undo step, move picked clips with their groups and loops, and
// the refusals that move nothing.
#include <QGuiApplication>

#include "tool_submodes_rig.h"

namespace {

int test_separation_cuts_the_dragged_range_out_in_one_undo() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Separation);
    const double a = r.x(kBar) + 40, b = r.x(kBar) + 100;
    CHECK(r.drag(a, b));
    CHECK(r.depth() == 1);
    std::vector<Region> rs = r.playlist(0).regions;
    std::sort(rs.begin(), rs.end(),
              [](const Region& a, const Region& b) { return a.position < b.position; });
    CHECK(rs.size() == 3);
    CHECK(rs[0].position == kBar && rs[2].end() == 3 * kBar);
    CHECK(rs[0].end() == rs[1].position && rs[1].end() == rs[2].position);
    CHECK(std::abs(rs[1].length - 60 * static_cast<Frames>(kFpp)) < 2 * static_cast<Frames>(kFpp));
    // The cut-out piece is what is selected, ready for the Time grabber.
    CHECK(r.c.selection().region == rs[1].id);
    CHECK(r.c.undo(r.why) && r.playlist(0).regions.size() == 1);
    // A range over the whole clip has nothing to separate: refused, nothing cut.
    CHECK(!r.drag(r.x(kBar), r.x(3 * kBar) + 50));
    CHECK(r.why.find("whole clip") != std::string::npos);
    CHECK(r.playlist(0).regions.size() == 1 && r.depth() == 0);
    return 0;
}

int test_object_moves_the_picked_clips_together_in_one_undo() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Object);
    const double px = r.x(2 * kBar);
    // A plain click picks one; Shift adds another on a different track.
    CHECK(r.drag(px, px, 0));
    CHECK(r.c.selection().objects == std::vector<Id>{10});
    r.c.set_drag_keys(false, true);
    CHECK(r.drag(px, px + 40, 1));
    r.c.set_drag_keys(false, false);
    CHECK(r.depth() == 1);
    CHECK(r.playlist(0).regions[0].position == kBar + 40 * static_cast<Frames>(kFpp));
    CHECK(r.playlist(1).regions[0].position == kBar + 40 * static_cast<Frames>(kFpp));
    CHECK(r.playlist(2).regions[0].position == kBar);   // not picked: stays
    CHECK(r.c.undo(r.why));
    CHECK(r.playlist(0).regions[0].position == kBar && r.playlist(1).regions[0].position == kBar);
    // A Shift-click on a picked clip takes it out of the set.
    r.c.set_drag_keys(false, true);
    CHECK(r.drag(px, px, 0));
    r.c.set_drag_keys(false, false);
    CHECK(r.c.selection().objects == std::vector<Id>{20});
    // A click on a clip outside the set picks that one alone.
    CHECK(r.drag(px, px, 2));
    CHECK(r.c.selection().objects == std::vector<Id>{30});
    // Another tool forgets the set.
    r.c.set_tool(Tool::Smart);
    CHECK(r.c.press(px, r.y(0), r.why));
    CHECK(r.c.selection().objects.empty());
    return 0;
}

int test_separation_press_inside_the_selection_carries_it() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Separation);
    const Frames a = kBar + 48000, b = 2 * kBar;   // x 120..160 of 80..240
    r.c.select_range(0, a, b, 1);
    // A click inside the range keeps it and cuts nothing.
    CHECK(r.drag(r.x(a) + 10, r.x(a) + 10));
    CHECK(r.depth() == 0 && r.c.selection().start == a && r.c.selection().end == b);
    // Carried 200 px on: while in the hand both remainders and the piece are drawn.
    CHECK(r.c.press(r.x(a) + 10, r.y(0), r.why));
    r.c.move(r.x(a) + 210, r.y(0));
    CHECK(body_drawn(r, r.x(kBar), r.x(a)));
    CHECK(body_drawn(r, r.x(b), r.x(3 * kBar)));
    CHECK(body_drawn(r, r.x(a) + 200, r.x(b) + 200));
    CHECK(r.c.release(r.x(a) + 210, r.y(0), r.why));
    const Frames to = a + 200 * static_cast<Frames>(kFpp);
    const std::vector<Region> rs = by_position(r.playlist(0));
    CHECK(r.depth() == 1 && rs.size() == 3);   // cut and move are one step
    CHECK(rs[0].position == kBar && rs[0].end() == a);
    CHECK(rs[1].position == b && rs[1].end() == 3 * kBar);
    CHECK(rs[2].position == to && rs[2].length == b - a);
    CHECK(r.c.selection().region == rs[2].id);
    CHECK(r.c.undo(r.why) && r.playlist(0).regions.size() == 1);
    CHECK(r.playlist(0).regions[0].length == 2 * kBar);
    // A selected clip is carried whole, uncut.
    r.c.select_region(10);
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) + 40));
    CHECK(r.playlist(0).regions.size() == 1);
    CHECK(r.playlist(0).regions[0].position == kBar + 40 * static_cast<Frames>(kFpp));
    return 0;
}

int test_separation_drag_to_cut_keeps_the_clip_drawn() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Separation);
    CHECK(r.c.press(r.x(kBar) + 40, r.y(0), r.why));
    r.c.move(r.x(kBar) + 100, r.y(0));
    CHECK(body_drawn(r, r.x(kBar), r.x(3 * kBar)));
    return 0;
}

int test_object_takes_a_loop_whole() {
    Rig r;
    r.c.select_region(10);
    CHECK(r.c.loop_clip(1, r.why));
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Object);
    CHECK(r.drag(r.x(4 * kBar), r.x(4 * kBar) + 40));   // held by the repeat
    CHECK(r.c.selection().objects.size() == 2 && r.depth() == 2);
    const std::vector<Region> rs = by_position(r.playlist(0));
    const Frames moved = 40 * static_cast<Frames>(kFpp);
    CHECK(rs.size() == 2 && rs[0].position == kBar + moved && rs[1].position == 3 * kBar + moved);
    CHECK(rs[0].clip_group != 0 && rs[0].clip_group == rs[1].clip_group);
    // Choosing another tool or mode drops the picks at once.
    r.c.set_grab_mode(GrabMode::Time);
    CHECK(r.c.selection().objects.empty());
    CHECK(r.c.undo(r.why) && by_position(r.playlist(0))[0].position == kBar);
    return 0;
}

int test_a_frozen_track_refuses_object_and_carry() {
    Rig r(true);
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Object);
    const double px = r.x(2 * kBar);
    CHECK(r.drag(px, px, 2));
    r.c.set_drag_keys(false, true);
    CHECK(!r.drag(px, px + 40, 0));
    r.c.set_drag_keys(false, false);
    CHECK(r.why.find("frozen") != std::string::npos && r.depth() == 0);
    CHECK(r.playlist(0).regions[0].position == kBar && r.playlist(2).regions[0].position == kBar);
    r.why.clear();
    r.c.set_grab_mode(GrabMode::Separation);
    r.c.select_range(2, kBar + 48000, 2 * kBar, 1);
    CHECK(!r.c.press(px - 20, r.y(2), r.why));
    CHECK(r.why.find("frozen") != std::string::npos && r.depth() == 0);
    return 0;
}

int test_object_refuses_in_shuffle_and_stops_at_the_session_start() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Object);
    r.c.set_mode(EditMode::Shuffle);
    CHECK(!r.c.press(r.x(2 * kBar), r.y(0), r.why));
    CHECK(r.why.find("Slip and Grid") != std::string::npos && r.depth() == 0);
    r.c.set_mode(EditMode::Slip);
    // Dragged far left, the set stops at the session start; nothing is refused.
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) - 500, 0));
    CHECK(r.playlist(0).regions[0].position == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_separation_cuts_the_dragged_range_out_in_one_undo() != 0) return 1;
    if (test_separation_press_inside_the_selection_carries_it() != 0) return 1;
    if (test_separation_drag_to_cut_keeps_the_clip_drawn() != 0) return 1;
    if (test_object_moves_the_picked_clips_together_in_one_undo() != 0) return 1;
    if (test_object_takes_a_loop_whole() != 0) return 1;
    if (test_a_frozen_track_refuses_object_and_carry() != 0) return 1;
    if (test_object_refuses_in_shuffle_and_stops_at_the_session_start() != 0) return 1;
    std::printf("test_tool_grab_modes: ok\n");
    return 0;
}
