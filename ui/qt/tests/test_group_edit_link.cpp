// SPDX-License-Identifier: GPL-3.0-or-later
//
// An Edit group links edits on the timeline (ADR-0287 section 2): a range or a
// clip selected on one member is selected on them all, and each edit is one
// undo step on every one. A suspended group and a Mix group link nothing, a
// member whose clip lies elsewhere is left alone and named, and a frozen
// member refuses the whole edit.
#include "multi_clip_rig.h"

namespace {

constexpr Frames kFrom = kBar + kBar / 4;
constexpr Frames kTo = kBar + kBar / 2;
constexpr Frames kGrip = 2400;   // two pixels: inside an edge's trim zone

// Clips 10 (track 0) and 20 (track 1) start and end together; 40 (track 3) does not.
bool group(Rig& r, std::vector<int> tracks, std::uint8_t attrs = kGroupEdit) {
    return r.c.group_track_list(tracks, "Kit", attrs, -1, r.why);
}

bool pair_at(const Rig& r, Frames at) { return r.at(0, 10, at) && r.at(1, 20, at); }

bool others_untouched(const Rig& r) {
    return r.at(0, 11, 3 * kBar) && r.on(2).size() == 1 && r.at(2, 30, 2 * kBar + kBar / 4) &&
           r.on(3).size() == 1 && r.at(3, 40, kBar) && r.on(3)[0].length == 5 * kBar;
}

const std::string& name_of(const Rig& r, int row) {
    return r.doc.snapshot().edit->tracks[static_cast<std::size_t>(row)]->name;
}

int test_a_range_on_one_member_covers_them_all() {
    Rig r(Tool::Select);
    CHECK(group(r, {0, 3}));
    const std::size_t depth = r.depth();
    CHECK(r.drag(kFrom, 3, kTo, 3));
    CHECK((r.c.selected_tracks() == std::vector<int>{0, 3}));
    CHECK(r.c.selection().start == kFrom && r.c.selection().end == kTo);
    CHECK(r.c.lead_track() == 3);   // a one-track command acts where the hand was
    CHECK(r.c.separate(r.why));
    CHECK(r.depth() == depth + 1);
    CHECK(r.on(0).size() == 4 && r.on(3).size() == 3 && r.on(1).size() == 1);
    CHECK(r.c.clear(r.why));
    CHECK(r.depth() == depth + 2 && r.on(0).size() == 3 && r.on(3).size() == 2);
    CHECK(r.c.undo(r.why) && r.c.undo(r.why));
    CHECK(pair_at(r, kBar) && others_untouched(r));
    return 0;
}

int test_a_click_in_time_separates_every_member() {
    Rig r(Tool::Select);
    CHECK(group(r, {0, 1}));
    CHECK(r.click(kIn10, 1));
    CHECK(r.c.separate(r.why));
    CHECK(r.on(0).size() == 3 && r.on(1).size() == 2);
    CHECK(r.on(0)[1].position == kIn10 && r.on(1)[1].position == kIn10);
    return 0;
}

int test_a_cut_range_comes_back_on_members_that_lie_apart() {
    Rig r(Tool::Select);
    CHECK(group(r, {0, 3}));
    CHECK(r.drag(kFrom, 0, kTo, 0) && r.c.cut(r.why));
    CHECK(r.click(7 * kBar, 3));
    CHECK(r.c.paste(r.why));
    CHECK(r.on(0).back().position == 7 * kBar && r.on(3).back().position == 7 * kBar);
    CHECK(r.on(1).size() == 1 && r.on(2).size() == 1);
    return 0;
}

int test_a_clip_is_selected_and_moved_with_its_group() {
    Rig r;
    CHECK(group(r, {0, 1}));
    const std::size_t depth = r.depth();
    CHECK(r.click(kIn10, 0));
    CHECK((r.picks() == std::vector<Id>{10, 20}));
    r.c.clear_selection();
    // Not selected before: one press and drag takes both.
    CHECK(r.drag(kIn20, 1, kIn20 + kBar / 2, 1));
    CHECK(pair_at(r, kBar + kBar / 2) && r.depth() == depth + 1);
    CHECK((r.picks() == std::vector<Id>{10, 20}));
    CHECK(r.c.nudge(1, r.why));
    CHECK(r.on(0)[0].position > kBar + kBar / 2 && r.on(0)[0].position == r.on(1)[0].position);
    CHECK(r.depth() == depth + 2);
    CHECK(r.c.undo(r.why) && r.c.undo(r.why));
    CHECK(pair_at(r, kBar) && others_untouched(r));
    return 0;
}

int test_clear_cut_paste_and_duplicate_on_linked_clips() {
    Rig r;
    CHECK(group(r, {0, 1}));
    const std::size_t depth = r.depth();
    CHECK(r.click(kIn10, 0) && r.c.duplicate(r.why));
    CHECK(pair_at(r, kBar) && pair_at(r, 2 * kBar) && r.depth() == depth + 1);
    CHECK(r.c.undo(r.why));
    CHECK(r.click(kIn10, 0) && r.c.clear(r.why));
    CHECK(r.on(0).size() == 1 && r.on(1).empty() && r.depth() == depth + 1);
    CHECK(r.c.undo(r.why));
    CHECK(r.click(kIn20, 1) && r.c.cut(r.why));
    CHECK(r.on(0).size() == 1 && r.on(1).empty());
    CHECK(r.c.paste(r.why));
    CHECK(pair_at(r, kBar) && others_untouched(r) && r.depth() == depth + 2);
    return 0;
}

int test_repeat_and_clip_gain_on_linked_clips() {
    Rig r;
    CHECK(group(r, {0, 1}));
    CHECK(r.click(kIn10, 0) && r.c.nudge_clip_gain(3.0f, r.why));
    CHECK(r.on(0)[0].gain_db == 3.0f && r.on(1)[0].gain_db == 3.0f);
    CHECK(r.c.repeat(2, r.why));
    CHECK(pair_at(r, 2 * kBar) && pair_at(r, 3 * kBar));
    return 0;
}

int test_a_trim_moves_the_same_edge_on_every_member() {
    Rig r;
    CHECK(group(r, {0, 1}));
    const std::size_t depth = r.depth();
    const Frames grip = 2 * kBar - kGrip, to = grip - kBar / 2;
    CHECK(r.c.press(r.x(grip), r.y(0), r.why));
    r.c.move(r.x(to), r.y(0));
    CHECK(r.c.drag().linked.size() == 2 && r.c.drag().previews.size() == 2);
    CHECK(r.depth() == depth);
    CHECK(r.c.release(r.x(to), r.y(0), r.why));
    CHECK(r.on(0)[0].length == kBar / 2 && r.on(1)[0].length == kBar / 2);
    CHECK(r.depth() == depth + 1);
    CHECK((r.picks() == std::vector<Id>{10, 20}));
    CHECK(r.c.undo(r.why) && r.on(1)[0].length == kBar && others_untouched(r));
    return 0;
}

// Clip 10 has 10000 frames of audio before its start and clip 20 has 20000.
int test_a_trim_stops_where_the_first_member_runs_out() {
    Rig r;
    CHECK(group(r, {0, 1}));
    CHECK(r.drag(kBar + kGrip, 1, kBar / 2, 1));
    CHECK(r.on(0)[0].position == kBar - origin_of(10));
    CHECK(r.on(1)[0].position == kBar - origin_of(10));
    return 0;
}

bool drag_fade_in(Rig& r, int row, Frames length) {
    const double y = r.c.view().y_of_track(row) + 3;
    if (!r.c.press(r.x(kBar) + 2, y, r.why)) return false;
    r.c.move(r.x(kBar + length), y);
    return r.c.release(r.x(kBar + length), y, r.why);
}

int test_a_fade_is_drawn_and_cleared_on_every_member() {
    Rig r;
    CHECK(group(r, {0, 1}));
    const std::size_t depth = r.depth();
    CHECK(drag_fade_in(r, 0, kBar / 4));
    CHECK(r.on(0)[0].fade_in.length == kBar / 4 && r.on(1)[0].fade_in.length == kBar / 4);
    CHECK(r.depth() == depth + 1);
    // The range of exactly that fade: Clear takes the fades, not the audio.
    r.c.select_range(0, kBar, kBar + kBar / 4);
    CHECK(r.c.clear(r.why));
    CHECK(r.on(0)[0].fade_in.length == 0 && r.on(1)[0].fade_in.length == 0);
    CHECK(pair_at(r, kBar) && r.on(1)[0].length == kBar && r.depth() == depth + 2);
    return 0;
}

int test_shuffle_ripples_every_member() {
    Rig r;
    CHECK(group(r, {0, 1}));
    r.c.set_mode(EditMode::Shuffle);
    const std::size_t depth = r.depth();
    CHECK(r.drag(kIn10, 0, kIn10 + kBar, 0));
    CHECK(pair_at(r, 2 * kBar) && r.at(0, 11, 3 * kBar) && r.depth() == depth + 1);
    CHECK(r.c.undo(r.why) && pair_at(r, kBar));
    CHECK(r.click(kIn10, 0) && r.c.clear(r.why));
    CHECK(r.on(1).empty() && r.on(0).size() == 1 && r.at(0, 11, 2 * kBar));
    CHECK(r.depth() == depth + 1);
    return 0;
}

int test_spot_places_every_member() {
    Rig r;
    CHECK(group(r, {0, 1}));
    r.c.set_mode(EditMode::Spot);
    CHECK(r.click(kIn10, 0) && r.c.spot_region(6 * kBar, r.why));
    CHECK(pair_at(r, 6 * kBar));
    return 0;
}

int test_a_suspended_or_mix_group_links_nothing() {
    for (const bool suspended : {true, false}) {
        Rig r;
        CHECK(group(r, {0, 1}, suspended ? kGroupEdit : kGroupVolume));
        if (suspended) CHECK(r.c.toggle_group_suspend(0, r.why));
        CHECK(r.click(kIn10, 0) && (r.picks() == std::vector<Id>{10}));
        CHECK(r.c.clear(r.why));
        CHECK(r.on(0).size() == 1 && r.at(1, 20, kBar));
        CHECK(r.c.take_follow_notice().empty());
        r.c.select_range(0, kFrom, kTo);
        CHECK(r.c.selected_tracks() == std::vector<int>{0});
    }
    return 0;
}

int test_a_member_with_another_clip_is_left_alone_and_named() {
    Rig r;
    CHECK(group(r, {0, 3}));
    CHECK(r.click(kIn10, 0) && r.c.clear(r.why));
    CHECK(r.on(0).size() == 1 && r.on(3).size() == 1 && r.on(3)[0].length == 5 * kBar);
    const std::string note = r.c.take_follow_notice();
    CHECK(note.find(name_of(r, 3)) != std::string::npos);
    CHECK(note.find("left alone") != std::string::npos);
    CHECK(r.c.take_follow_notice().empty());
    return 0;
}

int test_a_frozen_member_refuses_the_whole_edit() {
    Rig r(Tool::Smart, GrabMode::Time, 1);
    CHECK(group(r, {0, 1}));
    const std::size_t depth = r.depth();
    const auto refused = [&r](bool ok) {
        const bool said = r.why.find("frozen") != std::string::npos;
        r.why.clear();
        return !ok && said;
    };
    CHECK(r.click(kIn10, 0));
    CHECK(refused(r.c.clear(r.why)));
    CHECK(refused(r.drag(kIn10, 0, kIn10 + kBar / 2, 0)));
    CHECK(refused(r.drag(2 * kBar - kGrip, 0, kBar + kBar / 2, 0)));
    CHECK(refused(drag_fade_in(r, 0, kBar / 4)));
    CHECK(r.depth() == depth && pair_at(r, kBar) && r.on(0)[0].length == kBar);
    return 0;
}

int test_the_next_track_is_past_the_group() {
    Rig r(Tool::Select);
    CHECK(group(r, {0, 1}));
    CHECK(r.click(kIn10, 0));
    CHECK((r.c.selected_tracks() == std::vector<int>{0, 1}));
    CHECK(r.c.select_next_track(1, r.why));
    CHECK(r.c.selected_tracks() == std::vector<int>{2});
    return 0;
}

// Edits reach the whole group; track commands stay on what the operator chose.
int test_the_chosen_tracks_leave_out_what_the_group_added() {
    using Rows = std::vector<int>;
    Rig r(Tool::Select);
    CHECK(group(r, {0, 1}));
    CHECK(r.drag(kFrom, 1, kTo, 1));
    CHECK((r.c.selected_tracks() == Rows{0, 1}) && r.c.chosen_tracks() == Rows{1});
    CHECK(r.c.chosen_run().first == 1 && r.c.chosen_run().count == 1);
    // An edit and a paste leave the choice as it was.
    CHECK(r.c.duplicate(r.why) && r.c.chosen_tracks() == Rows{1});
    CHECK(r.c.copy(r.why) && r.c.paste(r.why));
    CHECK((r.c.selected_tracks() == Rows{0, 1}) && r.c.chosen_tracks() == Rows{1});
    // Dragged over 1 and 2, the group adds 0.
    CHECK(r.drag(kFrom, 1, kTo, 2));
    CHECK((r.c.selected_tracks() == Rows{0, 1, 2}) && (r.c.chosen_tracks() == Rows{1, 2}));
    CHECK(r.c.lead_track() == 1);
    // Ctrl-click on a name adds to the chosen tracks, not to the linked ones.
    CHECK(r.drag(kFrom, 1, kTo, 1));
    r.c.click_track(3, false, true);
    CHECK((r.c.selected_tracks() == Rows{1, 3}));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_a_range_on_one_member_covers_them_all();
    failed += test_a_click_in_time_separates_every_member();
    failed += test_a_cut_range_comes_back_on_members_that_lie_apart();
    failed += test_a_clip_is_selected_and_moved_with_its_group();
    failed += test_clear_cut_paste_and_duplicate_on_linked_clips();
    failed += test_repeat_and_clip_gain_on_linked_clips();
    failed += test_a_trim_moves_the_same_edge_on_every_member();
    failed += test_a_trim_stops_where_the_first_member_runs_out();
    failed += test_a_fade_is_drawn_and_cleared_on_every_member();
    failed += test_shuffle_ripples_every_member();
    failed += test_spot_places_every_member();
    failed += test_a_suspended_or_mix_group_links_nothing();
    failed += test_a_member_with_another_clip_is_left_alone_and_named();
    failed += test_a_frozen_member_refuses_the_whole_edit();
    failed += test_the_next_track_is_past_the_group();
    failed += test_the_chosen_tracks_leave_out_what_the_group_added();
    if (failed != 0) return 1;
    std::printf("test_group_edit_link: ok\n");
    return 0;
}
