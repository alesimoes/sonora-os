// SPDX-License-Identifier: GPL-3.0-or-later
//
// Edits on tracks picked with Ctrl-click that are not one run, and clip gain
// on several picked clips: every one the window lights is edited, the track
// between them never is, and each command is one undo step.
#include <cmath>

#include "multi_clip_rig.h"
#include "peak_source.h"
#include "strip_silence.h"
#include "timeline_scene.h"

namespace {

// Inside clips 10 (track 0), 20 (track 1) and 40 (track 3), all from kBar.
constexpr Frames kFrom = kBar + kBar / 4;
constexpr Frames kTo = kBar + kBar / 2;

// Tracks 0 and 3 picked, 1 and 2 between them not.
void pick_outer(Rig& r, Frames a, Frames b) {
    r.c.select_range(0, a, b, 1);
    r.c.click_track(3, false, true);
}

bool outer_picked(const Rig& r) { return r.c.selected_tracks() == std::vector<int>{0, 3}; }

bool middle_untouched(const Rig& r) {
    return r.on(1).size() == 1 && r.at(1, 20, kBar) && r.on(1)[0].length == kBar &&
           r.on(2).size() == 1 && r.at(2, 30, 2 * kBar + kBar / 4);
}

bool as_it_was(const Rig& r) {
    return middle_untouched(r) && r.on(0).size() == 2 && r.at(0, 10, kBar) &&
           r.at(0, 11, 3 * kBar) && r.on(3).size() == 1 && r.at(3, 40, kBar) &&
           r.on(3)[0].length == 5 * kBar;
}

bool silent_between(const Rig& r, int row, Frames a, Frames b) {
    for (const Region& g : r.on(row)) {
        if (g.position < b && g.end() > a) return false;
    }
    return true;
}

int test_clear_acts_on_every_picked_track() {
    Rig r;
    pick_outer(r, kFrom, kTo);
    CHECK(outer_picked(r) && r.c.selection().has_range());
    CHECK(r.c.clear(r.why));
    CHECK(r.depth() == 1);
    CHECK(silent_between(r, 0, kFrom, kTo) && silent_between(r, 3, kFrom, kTo));
    CHECK(middle_untouched(r) && outer_picked(r));
    CHECK(r.c.undo(r.why) && as_it_was(r));
    return 0;
}

// The range matches a fade on the first picked track: it is still a range on
// several tracks, so the audio goes from each and not just that fade.
int test_clear_is_not_taken_for_the_first_tracks_fade() {
    Rig r;
    r.c.select_track(0);
    r.c.set_insertion(kFrom);
    CHECK(r.c.fade_to_start(r.why));
    CHECK(r.on(0)[0].fade_in.length == kBar / 4);
    pick_outer(r, kBar, kFrom);
    CHECK(r.c.clear(r.why));
    CHECK(silent_between(r, 0, kBar, kFrom) && silent_between(r, 3, kBar, kFrom));
    return 0;
}

int test_separate_cuts_every_picked_track() {
    Rig r;
    pick_outer(r, kFrom, kTo);
    CHECK(r.c.separate(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.on(0).size() == 4 && r.on(3).size() == 3);
    CHECK(r.on(3)[1].position == kFrom && r.on(3)[1].end() == kTo);
    CHECK(middle_untouched(r) && outer_picked(r));
    // And Heal joins them all again.
    CHECK(r.c.heal_separation(r.why));
    CHECK(r.depth() == 2 && as_it_was(r));
    return 0;
}

int test_duplicate_copies_every_picked_track() {
    Rig r;
    pick_outer(r, kBar, 2 * kBar);
    CHECK(r.c.duplicate(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.at(0, 10, 2 * kBar) && r.at(3, 40, 2 * kBar));
    CHECK(middle_untouched(r) && outer_picked(r));
    CHECK(r.c.selection().start == 2 * kBar && r.c.selection().end == 3 * kBar);
    CHECK(r.c.undo(r.why) && as_it_was(r));
    return 0;
}

int test_repeat_copies_every_picked_track() {
    Rig r;
    pick_outer(r, kBar, 2 * kBar);
    CHECK(r.c.repeat(2, r.why));
    CHECK(r.depth() == 1);
    for (const Frames at : {2 * kBar, 3 * kBar}) CHECK(r.at(0, 10, at) && r.at(3, 40, at));
    CHECK(middle_untouched(r) && outer_picked(r));
    return 0;
}

int test_delete_time_keeps_the_picked_tracks_in_step() {
    Rig r;
    pick_outer(r, kFrom, kTo);
    CHECK(r.c.delete_time(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.at(0, 11, 3 * kBar - (kTo - kFrom)));
    CHECK(r.on(3).back().end() == 6 * kBar - (kTo - kFrom));
    CHECK(middle_untouched(r) && outer_picked(r));
    CHECK(r.c.undo(r.why) && as_it_was(r));
    return 0;
}

int test_insert_time_keeps_the_picked_tracks_in_step() {
    Rig r;
    pick_outer(r, kFrom, kTo);
    CHECK(r.c.insert_time(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.at(0, 11, 3 * kBar + (kTo - kFrom)));
    CHECK(r.on(3).back().end() == 6 * kBar + (kTo - kFrom));
    CHECK(silent_between(r, 0, kFrom, kTo) && silent_between(r, 3, kFrom, kTo));
    CHECK(middle_untouched(r) && outer_picked(r));
    return 0;
}

// Loud but for source frames [60000, 90000), which clips 10, 20 and 40 hold.
class GapSource final : public PeakSource {
public:
    void peaks(Id, uint16_t, Frames first, double per, int count, PeakPair* out) const override {
        for (int i = 0; i < count; ++i) {
            const double at = static_cast<double>(first) + i * per;
            const float level = at >= 60000 && at < 90000 ? 0.0f : 0.5f;
            out[i] = PeakPair{-level, level};
        }
    }
};

int test_strip_silence_strips_every_picked_track() {
    Rig r;
    pick_outer(r, 0, 7 * kBar);
    CHECK(r.c.strip_silence(GapSource{}, StripParams{}, r.why));
    CHECK(r.depth() == 1);
    CHECK(r.on(0).size() == 4 && r.on(3).size() == 2);   // 10, 11 and 40 each in two
    CHECK(middle_untouched(r));
    return 0;
}

int test_a_frozen_picked_track_refuses_the_whole_clear() {
    Rig r(Tool::Smart, GrabMode::Time, 3);
    pick_outer(r, kFrom, kTo);
    CHECK(!r.c.clear(r.why) && r.why.find("frozen") != std::string::npos);
    CHECK(r.depth() == 0 && as_it_was(r));
    return 0;
}

// The range is drawn on each track it edits, and on no other.
int test_the_range_is_drawn_on_every_picked_track() {
    Rig r;
    pick_outer(r, kFrom, kTo);
    SyntheticPeakSource peaks(kRate, 120.0);
    Scene scene;
    build_timeline_scene(r.doc.snapshot(), r.c.view(), r.c.selection(), r.c.drag(), false,
                         GridValue::Bar, peaks, scene);
    const ViewState& v = r.c.view();
    const float x = static_cast<float>(v.x_of(kFrom));
    const auto filled = [&](int row) {
        for (const SceneRect& q : scene.top) {
            if (std::abs(q.x - x) < 0.5f && std::abs(q.y - v.y_of_track(row)) < 0.5 &&
                q.h >= v.row_h(row) - 1) {
                return true;
            }
        }
        return false;
    };
    CHECK(filled(0) && filled(3) && !filled(1) && !filled(2));
    return 0;
}

int test_clip_gain_changes_every_picked_clip() {
    Rig r;
    CHECK(r.click(kIn10, 0) && r.click(kIn20, 1, false, true));
    CHECK(r.c.nudge_clip_gain(3.0f, r.why));
    CHECK(r.depth() == 1);
    CHECK(r.on(0)[0].gain_db == 3.0f && r.on(1)[0].gain_db == 3.0f);
    CHECK(r.on(0)[1].gain_db == 0.0f && r.on(3)[0].gain_db == 0.0f);
    CHECK((r.picks() == std::vector<Id>{10, 20}));
    CHECK(r.c.set_clip_gain(-6.0f, r.why));
    CHECK(r.depth() == 2 && r.on(0)[0].gain_db == -6.0f && r.on(1)[0].gain_db == -6.0f);
    CHECK(!r.c.set_clip_gain(kMaxGainDb + 1.0f, r.why) && r.depth() == 2);
    // At the limit a nudge refuses rather than doing nothing in silence.
    CHECK(r.c.set_clip_gain(kMaxGainDb, r.why));
    CHECK(!r.c.nudge_clip_gain(1.0f, r.why) && r.why.find("limit") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_clear_acts_on_every_picked_track();
    failed += test_clear_is_not_taken_for_the_first_tracks_fade();
    failed += test_separate_cuts_every_picked_track();
    failed += test_duplicate_copies_every_picked_track();
    failed += test_repeat_copies_every_picked_track();
    failed += test_delete_time_keeps_the_picked_tracks_in_step();
    failed += test_insert_time_keeps_the_picked_tracks_in_step();
    failed += test_strip_silence_strips_every_picked_track();
    failed += test_a_frozen_picked_track_refuses_the_whole_clear();
    failed += test_the_range_is_drawn_on_every_picked_track();
    failed += test_clip_gain_changes_every_picked_clip();
    if (failed != 0) return 1;
    std::printf("test_picked_track_edits: ok\n");
    return 0;
}
