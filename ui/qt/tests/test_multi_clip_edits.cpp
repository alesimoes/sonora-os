// SPDX-License-Identifier: GPL-3.0-or-later
//
// Clear, Cut, Copy, Paste, Duplicate and Nudge on picked clips: all of them,
// at their places and tracks, one undo step each, and nothing between them.
#include "multi_clip_rig.h"

namespace {

// 10 and 11 on track 0, 20 on track 1.
bool pick_three(Rig& r) {
    return r.click(kIn10, 0) && r.click(kIn11, 0, false, true) && r.click(kIn20, 1, true);
}

int test_clear_removes_every_pick_in_one_undo() {
    Rig r;
    CHECK(pick_three(r));
    CHECK(r.c.clear(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.on(0).empty() && r.on(1).empty() && r.on(2).size() == 1 && r.on(3).size() == 1);
    CHECK(r.c.selection().objects.empty());
    CHECK(r.c.undo(r.why));
    CHECK(r.at(0, 10, kBar) && r.at(0, 11, 3 * kBar) && r.at(1, 20, kBar));
    return 0;
}

int test_paste_keeps_places_and_tracks_and_clears_only_under_each_clip() {
    Rig r;
    CHECK(pick_three(r));
    CHECK(r.c.copy(r.why));
    CHECK(r.depth() == 0);
    r.c.select_track(2);
    r.c.set_insertion(kBar);
    CHECK(r.c.paste(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.at(2, 10, kBar) && r.at(2, 11, 3 * kBar) && r.at(3, 20, kBar));
    CHECK(r.at(2, 30, 2 * kBar + kBar / 4));   // in the gap: untouched
    CHECK(r.on(3).size() == 2);                // the long clip keeps its rest
    CHECK(r.c.selection().objects.size() == 3);
    CHECK(r.c.undo(r.why));
    CHECK(r.on(2).size() == 1 && r.on(3).size() == 1 && r.on(3)[0].length == 5 * kBar);
    return 0;
}

int test_a_paste_over_one_long_clip_cuts_it_under_both_pieces() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn11, 0, false, true));
    CHECK(r.c.copy(r.why));
    r.c.select_track(3);
    r.c.set_insertion(2 * kBar);
    CHECK(r.c.paste(r.why));
    const std::vector<Region> rs = r.on(3);
    CHECK(rs.size() == 5);
    CHECK(rs[0].position == kBar && rs[0].length == kBar);
    CHECK(r.at(3, 10, 2 * kBar) && r.at(3, 11, 4 * kBar));
    CHECK(rs[2].position == 3 * kBar && rs[2].length == kBar);
    CHECK(rs[4].position == 5 * kBar && rs[4].end() == 6 * kBar);
    CHECK(r.depth() == 1);
    return 0;
}

int test_cut_removes_and_the_clipboard_holds_them() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.c.cut(r.why));
    CHECK(r.depth() == 1 && r.on(1).empty() && r.on(0).size() == 1);
    CHECK(r.c.paste(r.why));   // straight back where they were
    CHECK(r.at(0, 10, kBar) && r.at(1, 20, kBar) && r.at(0, 11, 3 * kBar));
    CHECK(r.depth() == 2);
    return 0;
}

int test_duplicate_places_copies_after_the_picks_and_picks_them() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.c.duplicate(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.at(0, 10, 2 * kBar) && r.at(1, 20, 2 * kBar));
    CHECK(r.at(0, 10, kBar) && r.at(1, 20, kBar));
    CHECK(r.c.selection().objects.size() == 2 && !r.c.selection().has_object(10));
    CHECK(r.c.undo(r.why) && r.on(0).size() == 2 && r.on(1).size() == 1);
    return 0;
}

int test_nudge_moves_every_pick_and_repeat_refuses() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.c.nudge(1, r.why));
    const Frames at = r.on(0)[0].position;
    CHECK(at > kBar && r.on(1)[0].position == at && r.depth() == 1);
    CHECK(!r.c.repeat(2, r.why));
    CHECK(r.why.find("picked clips") != std::string::npos && r.depth() == 1);
    return 0;
}

int test_shuffle_refuses_edits_on_several_picks() {
    Rig r;
    CHECK(pick_three(r));
    CHECK(r.c.copy(r.why));
    r.c.set_mode(EditMode::Shuffle);
    CHECK(!r.c.clear(r.why) && r.why.find("Shuffle") != std::string::npos);
    CHECK(!r.c.cut(r.why));
    CHECK(!r.c.duplicate(r.why));
    CHECK(!r.c.paste(r.why));
    CHECK(r.depth() == 0 && r.on(0).size() == 2);
    return 0;
}

// One frozen clip in the set and none is edited.
int test_edits_refuse_a_frozen_track_whole() {
    Rig r(Tool::Smart, GrabMode::Time, 1);
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(!r.c.clear(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(!r.c.cut(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(r.c.clipboard().empty());
    CHECK(!r.c.duplicate(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(r.c.copy(r.why));   // reading is not editing
    CHECK(!r.c.paste(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(r.depth() == 0);
    return 0;
}

int test_clear_refuses_a_frozen_clip_and_range() {
    Rig r(Tool::Smart, GrabMode::Time, 1);
    r.c.select_region(20);
    CHECK(!r.c.clear(r.why) && r.why.find("frozen") != std::string::npos);
    r.c.select_range(0, kBar, 2 * kBar, 2);
    CHECK(!r.c.clear(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(!r.c.cut(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(r.depth() == 0 && r.at(0, 10, kBar) && r.at(1, 20, kBar));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_clear_removes_every_pick_in_one_undo();
    failed += test_paste_keeps_places_and_tracks_and_clears_only_under_each_clip();
    failed += test_a_paste_over_one_long_clip_cuts_it_under_both_pieces();
    failed += test_cut_removes_and_the_clipboard_holds_them();
    failed += test_duplicate_places_copies_after_the_picks_and_picks_them();
    failed += test_nudge_moves_every_pick_and_repeat_refuses();
    failed += test_shuffle_refuses_edits_on_several_picks();
    failed += test_edits_refuse_a_frozen_track_whole();
    failed += test_clear_refuses_a_frozen_clip_and_range();
    if (failed != 0) return 1;
    std::printf("test_multi_clip_edits: ok\n");
    return 0;
}
