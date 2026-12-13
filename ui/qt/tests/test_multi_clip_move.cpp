// SPDX-License-Identifier: GPL-3.0-or-later
//
// What goes with several clips moved along their tracks, picked or grouped:
// the automation under each (Automation Follows Edit) and the crossfades
// between picked ones.
#include "automation_edit.h"
#include "multi_clip_rig.h"

namespace {

// Track 0's volume ride: `first` dB under 10 [1, 2) and `second` under 11,
// which starts at `at11`; 0 dB everywhere else.
bool ride(Rig& r, Frames at11) {
    r.c.set_automation_follows_edit(true);
    EditAutomation op;
    op.track = r.doc.snapshot().edit->tracks[0]->id;
    op.param = AutomationParam::Volume;
    op.from = 0;
    op.to = 20 * kBar;
    op.points = {{0, 0.f}, {kBar, 0.f}, {kBar, -6.f}, {2 * kBar, -6.f}};
    if (at11 > 2 * kBar) op.points.push_back({2 * kBar, 0.f});
    if (at11 > 2 * kBar) op.points.push_back({at11, 0.f});
    op.points.push_back({at11, -12.f});
    op.points.push_back({at11 + kBar, -12.f});
    op.points.push_back({at11 + kBar, 0.f});
    return r.doc.submit(op, r.why);
}

float level(const Rig& r, Frames at) {
    return lane_value_at(r.doc.snapshot().edit->tracks[0]->automation[0].get(), at, 99.f);
}

bool move_clip(Rig& r, Id region, Frames to) {
    return r.doc.submit(MoveRegion{r.playlist(0).id, region, to, kNoId}, r.why);
}

// The move is longer than the gap, so each clip lands past where the other was.
int test_automation_follows_every_pick_past_the_gap() {
    Rig r;
    CHECK(ride(r, 3 * kBar));
    CHECK(r.click(kIn10, 0) && r.click(kIn11, 0, false, true));
    const std::size_t before = r.depth();
    CHECK(r.drag(kIn10, 0, kIn10 + 4 * kBar, 0));
    CHECK(r.depth() == before + 1);
    const Frames moved = r.on(0)[0].position - kBar;
    CHECK(moved > 3 * kBar);
    CHECK(level(r, kIn10 + moved) == -6.f && level(r, kIn11 + moved) == -12.f);
    CHECK(level(r, kIn10) == 0.f && level(r, kIn11) == 0.f);
    CHECK(r.drag(kIn10 + moved, 0, kIn10, 0));   // and back again, leftward
    CHECK(level(r, kIn10) == -6.f && level(r, kIn11) == -12.f);
    CHECK(level(r, kIn10 + moved) == 0.f && level(r, kIn11 + moved) == 0.f);
    return 0;
}

int test_automation_follows_when_one_lands_where_the_other_was() {
    Rig r;
    CHECK(ride(r, 3 * kBar));
    CHECK(r.click(kIn10, 0) && r.click(kIn11, 0, false, true));
    CHECK(r.drag(kIn10, 0, kIn10 + 2 * kBar, 0));
    const Frames moved = r.on(0)[0].position - kBar;
    CHECK(level(r, kIn10 + moved) == -6.f && level(r, kIn11 + moved) == -12.f);
    CHECK(level(r, kIn10) == 0.f);
    return 0;
}

int test_nudging_adjacent_picks_keeps_the_seam() {
    Rig r;
    CHECK(move_clip(r, 11, 2 * kBar));
    CHECK(ride(r, 2 * kBar));
    CHECK(r.click(kIn10, 0) && r.click(2 * kBar + kBar / 2, 0, false, true));
    CHECK(r.c.nudge(1, r.why));
    const Frames moved = r.on(0)[0].position - kBar;
    CHECK(moved > 0);
    const Frames seam = 2 * kBar + moved;
    CHECK(level(r, seam - kBar / 2) == -6.f && level(r, seam + kBar / 2) == -12.f);
    CHECK(level(r, seam) == -12.f && level(r, seam - 1) == -6.f);
    CHECK(level(r, kBar + moved) == -6.f && level(r, kBar + moved - 1) == 0.f);
    return 0;
}

int test_a_crossfade_between_picks_moves_with_them() {
    for (const bool nudge : {false, true}) {
        Rig r;
        CHECK(move_clip(r, 11, 2 * kBar));
        Crossfade x;
        x.left = 10;
        x.right = 11;
        x.length = 4000;
        CHECK(r.doc.submit(SetCrossfade{r.playlist(0).id, x}, r.why));
        CHECK(r.click(kIn10, 0) && r.click(2 * kBar + kBar / 2, 0, false, true));
        const std::size_t before = r.depth();
        if (nudge) {
            CHECK(r.c.nudge(1, r.why));
        } else {
            CHECK(r.drag(kIn10, 0, kIn10 + kBar, 0));
        }
        CHECK(r.depth() == before + 1 && r.on(0)[0].position > kBar);
        CHECK(r.playlist(0).crossfades.size() == 1 && r.playlist(0).crossfades[0] == x);
    }
    return 0;
}

// A clip group is one move too, picked or not (submit_move's "Move Group").
int test_automation_follows_a_group_dragged_past_its_gap() {
    Rig r;
    CHECK(ride(r, 3 * kBar));
    r.c.select_range(0, kBar, 4 * kBar);
    CHECK(r.c.group_clips(r.why));
    CHECK(r.c.select_region(10));
    const std::size_t before = r.depth();
    CHECK(r.drag(kIn10, 0, kIn10 + 4 * kBar, 0));
    CHECK(r.depth() == before + 1 && r.doc.undo_label() == "Move Group");
    const Frames moved = r.on(0)[0].position - kBar;
    CHECK(moved > 3 * kBar);
    CHECK(level(r, kIn10 + moved) == -6.f && level(r, kIn11 + moved) == -12.f);
    CHECK(level(r, kIn10) == 0.f && level(r, kIn11) == 0.f);
    return 0;
}

int test_nudging_a_butted_group_keeps_the_seam() {
    Rig r;
    CHECK(move_clip(r, 11, 2 * kBar));
    CHECK(ride(r, 2 * kBar));
    r.c.select_range(0, kBar, 3 * kBar);
    CHECK(r.c.group_clips(r.why));
    CHECK(r.c.select_region(10));
    CHECK(r.c.nudge(1, r.why));
    const Frames moved = r.on(0)[0].position - kBar;
    CHECK(moved > 0);
    const Frames seam = 2 * kBar + moved;
    CHECK(level(r, seam) == -12.f && level(r, seam - 1) == -6.f);
    CHECK(level(r, kBar + moved) == -6.f && level(r, kBar + moved - 1) == 0.f);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_automation_follows_every_pick_past_the_gap();
    failed += test_automation_follows_when_one_lands_where_the_other_was();
    failed += test_nudging_adjacent_picks_keeps_the_seam();
    failed += test_a_crossfade_between_picks_moves_with_them();
    failed += test_automation_follows_a_group_dragged_past_its_gap();
    failed += test_nudging_a_butted_group_keeps_the_seam();
    if (failed != 0) return 1;
    std::printf("test_multi_clip_move: ok\n");
    return 0;
}
