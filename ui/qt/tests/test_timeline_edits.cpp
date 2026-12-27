// SPDX-License-Identifier: GPL-3.0-or-later
//
// The edits the timeline's keys gained: Trim to Selection, Insert Silence and
// Mute Clip (one undo step each, nothing outside the target touched), fades on
// whole clips, grouping picked clips, what Cut and Paste do with automation,
// and growing the selection.
#include "multi_clip_rig.h"

#include "automation_edit.h"

namespace {

bool mentions(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

bool pick_two(Rig& r) { return r.click(kIn10, 0) && r.click(kIn20, 1, false, true); }

int test_trim_to_selection() {
    Rig r;
    r.c.select_range(3, 2 * kBar, 3 * kBar);
    CHECK(r.c.trim_to_selection(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.on(3).size() == 1 && r.on(3)[0].position == 2 * kBar && r.on(3)[0].end() == 3 * kBar);
    CHECK(r.on(3)[0].source_offset == origin_of(40) + kBar);
    CHECK(r.on(0).size() == 2 && r.on(2)[0].length == kBar / 4);   // other tracks stay
    CHECK(r.c.undo(r.why));
    CHECK(r.on(3)[0].position == kBar && r.on(3)[0].length == 5 * kBar);

    // Refused, and nothing changed: a clip rather than a range, a range that
    // no clip reaches out of, and Shuffle.
    CHECK(r.click(kIn10, 0));
    CHECK(!r.c.trim_to_selection(r.why) && mentions(r.why, "drag a time range"));
    r.c.select_range(0, 0, 5 * kBar);
    CHECK(!r.c.trim_to_selection(r.why) && mentions(r.why, "nothing to trim"));
    r.c.set_mode(EditMode::Shuffle);
    r.c.select_range(3, 2 * kBar, 3 * kBar);
    CHECK(!r.c.trim_to_selection(r.why) && mentions(r.why, "Shuffle"));
    CHECK(r.depth() == 0);
    return 0;
}

int test_insert_silence() {
    Rig r;
    r.c.select_range(3, 2 * kBar, 3 * kBar);
    CHECK(r.c.insert_silence(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.on(3).size() == 2);
    CHECK(r.on(3)[0].end() == 2 * kBar && r.on(3)[1].position == 3 * kBar);
    CHECK(r.on(3)[1].end() == 6 * kBar);   // nothing moved
    CHECK(r.c.selection().start == 2 * kBar && r.c.selection().end == 3 * kBar);
    CHECK(!r.c.insert_silence(r.why) && r.depth() == 1);   // silent already
    CHECK(r.c.undo(r.why) && r.on(3).size() == 1);

    // Shuffle opens the range instead: no audio goes, the rest is later.
    r.c.set_mode(EditMode::Shuffle);
    r.c.select_range(3, 2 * kBar, 3 * kBar);
    CHECK(r.c.insert_silence(r.why));
    CHECK(r.on(3).size() == 2);
    CHECK(r.on(3)[1].position == 3 * kBar && r.on(3)[1].end() == 7 * kBar);
    CHECK(r.on(3)[1].source_offset == origin_of(40) + kBar);
    return 0;
}

int test_mute_picked_clips() {
    Rig r;
    CHECK(pick_two(r));
    CHECK(r.c.toggle_clip_mute(r.why));
    CHECK(r.depth() == 1 && r.doc.undo_label() == "Mute Clip");
    CHECK(r.on(0)[0].mute && r.on(1)[0].mute && !r.on(0)[1].mute);
    CHECK(r.at(0, 10, kBar) && r.at(1, 20, kBar));
    CHECK(r.c.selection().objects.size() == 2);   // so the next press unmutes them
    CHECK(r.c.toggle_clip_mute(r.why));
    CHECK(!r.on(0)[0].mute && !r.on(1)[0].mute);
    CHECK(r.c.undo(r.why) && r.on(0)[0].mute);
    CHECK(r.c.undo(r.why) && !r.on(0)[0].mute && r.on(0)[0].id == 10);

    // One of two muted: all go silent, as a track mute does.
    CHECK(r.click(kIn10, 0) && r.c.toggle_clip_mute(r.why));
    CHECK(pick_two(r) && r.c.toggle_clip_mute(r.why));
    CHECK(r.on(0)[0].mute && r.on(1)[0].mute);

    r.c.select_range(2, 0, kBar);
    const std::size_t depth = r.depth();
    CHECK(!r.c.toggle_clip_mute(r.why) && mentions(r.why, "nothing was muted"));
    CHECK(r.depth() == depth);
    return 0;
}

int test_mute_keeps_crossfade_and_group() {
    Rig r;
    r.c.select_range(3, 2 * kBar, 2 * kBar);
    r.c.set_insertion(3 * kBar);
    CHECK(r.c.separate(r.why) && r.on(3).size() == 2);
    SetCrossfade x;
    x.playlist = r.playlist(3).id;
    x.crossfade.left = r.on(3)[0].id;
    x.crossfade.right = r.on(3)[1].id;
    x.crossfade.length = 480;
    CHECK(r.doc.submit(x, r.why));
    CHECK(r.click(2 * kBar, 3));
    CHECK(r.c.toggle_clip_mute(r.why));
    CHECK(r.on(3)[0].mute && !r.on(3)[1].mute);
    CHECK(r.playlist(3).crossfades.size() == 1);
    CHECK(r.playlist(3).crossfades[0].left == r.on(3)[0].id);
    CHECK(r.playlist(3).crossfades[0].length == 480);

    Rig g;
    CHECK(g.click(kIn10, 0) && g.click(kIn11, 0, false, true));
    CHECK(g.c.group_clips(g.why));
    CHECK(g.click(kIn10, 0) && g.c.toggle_clip_mute(g.why));
    CHECK(g.on(0)[0].mute && g.on(0)[1].mute);   // a group is one clip
    CHECK(g.on(0)[0].clip_group != 0 && g.on(0)[0].clip_group == g.on(0)[1].clip_group);
    CHECK(g.on(0)[0].clip_group == g.on(0)[0].id || g.on(0)[0].clip_group == g.on(0)[1].id);
    return 0;
}

int test_mute_refuses_a_frozen_track() {
    Rig r(Tool::Smart, GrabMode::Time, 0);
    CHECK(r.c.select_region(10));
    CHECK(!r.c.toggle_clip_mute(r.why) && !r.why.empty());
    CHECK(r.depth() == 0 && !r.on(0)[0].mute);
    return 0;
}

int test_group_picked_clips() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn11, 0, false, true));
    CHECK(r.c.group_clips(r.why) && r.depth() == 1);
    CHECK(r.on(0)[0].clip_group != 0 && r.on(0)[0].clip_group == r.on(0)[1].clip_group);
    CHECK(r.on(1)[0].clip_group == 0);

    Rig two;
    CHECK(pick_two(two));
    CHECK(!two.c.group_clips(two.why) && mentions(two.why, "one track"));
    CHECK(two.depth() == 0);
    return 0;
}

int test_fades_on_picked_clips() {
    Rig r;
    CHECK(pick_two(r));
    FadeTarget t;
    CHECK(r.c.fade_target(t, r.why) && t.kind == FadeTarget::Kind::Both && !t.existing);
    FadeSettings s;
    s.length = 960;
    CHECK(r.c.apply_fades(s, r.why));
    CHECK(r.depth() == 1);
    for (const int row : {0, 1}) {
        CHECK(r.on(row)[0].fade_in.length == 960 && r.on(row)[0].fade_out.length == 960);
    }
    CHECK(r.on(0)[1].fade_in.length == 0);
    CHECK(r.c.selection().objects.size() == 2);

    // Longer than fits: half the clip each, and it says so.
    s.length = kBar;
    CHECK(r.c.apply_fades(s, r.why) && mentions(r.why, "shortened to fit"));
    CHECK(r.on(0)[0].fade_in.length == kBar / 2 && r.on(0)[0].fade_out.length == kBar / 2);

    CHECK(r.c.remove_fades(r.why) && r.depth() == 3);
    CHECK(r.on(0)[0].fade_in.length == 0 && r.on(1)[0].fade_out.length == 0);
    CHECK(!r.c.remove_fades(r.why) && mentions(r.why, "none of the selected clips"));

    CHECK(r.click(kIn10, 0));
    CHECK(r.c.fade_selection(r.why));   // F on one whole clip
    CHECK(r.on(0)[0].fade_in.length > 0 && r.on(0)[0].fade_out.length > 0);
    return 0;
}

float level(const Rig& r, Frames at) {
    return lane_value_at(r.doc.snapshot().edit->tracks[0]->automation[0].get(), at, 99.f);
}

int test_cut_takes_automation_and_paste_says_it_did_not() {
    Rig r;
    r.c.set_automation_follows_edit(true);
    EditAutomation op;
    op.track = r.doc.snapshot().edit->tracks[0]->id;
    op.param = AutomationParam::Volume;
    op.from = 0;
    op.to = 20 * kBar;
    op.points = {{0, 0.f}, {kBar, 0.f}, {kBar, -6.f}, {2 * kBar, -6.f}, {2 * kBar, 0.f}};
    CHECK(r.doc.submit(op, r.why));
    CHECK(level(r, kIn10) == -6.f);
    CHECK(r.click(kIn10, 0));
    const std::size_t depth = r.depth();
    CHECK(r.c.cut(r.why) && r.depth() == depth + 1);
    CHECK(level(r, kIn10) == 0.f);
    r.c.set_insertion(5 * kBar);
    CHECK(r.c.paste(r.why));
    CHECK(mentions(r.c.take_follow_notice(), "without their automation"));
    CHECK(r.c.undo(r.why) && r.c.undo(r.why));
    CHECK(level(r, kIn10) == -6.f && r.at(0, 10, kBar));
    return 0;
}

int test_extending_the_selection() {
    Rig r;
    std::vector<Frames> located;
    r.c.set_locator([&located](Frames f) { located.push_back(f); });
    r.c.select_tracks({0, 1});
    r.c.set_insertion(kIn10);
    CHECK(r.c.extend_to_clip_boundary(true, r.why));
    CHECK(r.c.selection().start == kIn10 && r.c.selection().end == 2 * kBar);
    CHECK(r.c.extend_to_clip_boundary(true, r.why) && r.c.selection().end == 3 * kBar);
    CHECK(r.c.extend_to_clip_boundary(false, r.why) && r.c.selection().start == kBar);
    CHECK(r.c.selection().end == 3 * kBar);
    CHECK(!r.c.extend_to_clip_boundary(false, r.why) && r.c.selection().start == kBar);
    CHECK(r.c.extend_to_session(false, r.why) && r.c.selection().start == 0);
    CHECK(!r.c.extend_to_session(false, r.why));
    CHECK(r.c.extend_to_session(true, r.why) && r.c.selection().end == r.c.session_end());
    CHECK(r.c.selected_tracks() == (std::vector<int>{0, 1}));
    CHECK(located.empty());   // the playhead stays
    return 0;
}

int test_snap_nudge_and_marker() {
    Rig r;
    r.c.set_grid(GridValue::Bar);
    CHECK(!r.c.snap() && r.c.toggle_snap(r.why) && r.c.snap() && r.c.grid_lines());
    CHECK(r.c.add_marker("Verse", EditController::MarkerPlace{kBar, 0}, r.why));
    const Id m = r.c.markers().markers.front().id;
    CHECK(r.c.drag_marker(m, r.x(2 * kBar + 700), r.why));
    CHECK(r.c.markers().markers.front().position == 2 * kBar);   // snapped in Slip
    CHECK(r.c.toggle_snap(r.why) && !r.c.snap());
    r.c.set_mode(EditMode::Grid);
    CHECK(!r.c.toggle_snap(r.why) && mentions(r.why, "Grid mode always snaps"));

    // Nothing selected but the cursor: Nudge moves it and edits nothing.
    const std::size_t depth = r.depth();
    r.c.set_nudge_value(NudgeValue::FollowGrid);
    r.c.set_insertion(2 * kBar);
    CHECK(r.c.nudge(1, r.why) && r.c.selection().insertion == 3 * kBar);
    CHECK(r.c.nudge(-1, r.why) && r.c.selection().insertion == 2 * kBar);
    r.c.set_insertion(0);
    CHECK(!r.c.nudge(-1, r.why) && r.depth() == depth);
    return 0;
}

}  // namespace

int main() {
    for (int (*test)() :
         {test_trim_to_selection, test_insert_silence, test_mute_picked_clips,
          test_mute_keeps_crossfade_and_group, test_mute_refuses_a_frozen_track,
          test_group_picked_clips, test_fades_on_picked_clips,
          test_cut_takes_automation_and_paste_says_it_did_not, test_extending_the_selection,
          test_snap_nudge_and_marker}) {
        if (test() != 0) return 1;
    }
    std::printf("ui timeline edits: ok\n");
    return 0;
}
