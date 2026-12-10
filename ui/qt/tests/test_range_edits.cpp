// SPDX-License-Identifier: GPL-3.0-or-later
//
// Range edits on several tracks (ADR-0363 sections 4 to 6), from the
// controller: nudge and body drag move the range on every target track,
// clip gain changes only inside the range, cut/copy honour picked tracks;
// each is one undo step, and a MIDI track left alone is a held notice.
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr Frames kBar = 96000;
constexpr Frames kBeat = 24000;
// The range every test selects: it cuts each region [kBar, 3 * kBar).
constexpr Frames kFrom = kBar + kBeat;
constexpr Frames kTo = 2 * kBar;

Region make_region(Id id, Frames at, Frames length) {
    Region r;
    r.id = id;
    r.name = "R";
    r.position = at;
    r.length = length;
    r.source_offset = at;
    r.channels = {{100, 0}};
    return r;
}

// Tracks 0-2: one region [kBar, 3 * kBar), ids 10, 20, 30, on a synthetic
// 20-bar source. Track 3: MIDI.
Snapshot rig() {
    Snapshot s = make_empty_session(4, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.path = "Audio Files/Take 1.wav";
    take.length = 20 * kBar;
    pool->sources.push_back(take);
    s.sources = pool;
    s.next_id = 200;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (int row = 0; row < 3; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[row]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        p->regions = {make_region(10 * (row + 1), kBar, 2 * kBar)};
        t->playlists[0] = p;
        edit->tracks[row] = t;
    }
    auto midi = std::make_shared<TrackEdit>(*edit->tracks[3]);
    midi->kind = TrackKind::Midi;
    edit->tracks[3] = midi;
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc{rig()};
    EditController c{doc};
    std::string why;
    Rig() {
        c.set_viewport(1000, 200);
        c.set_mode(EditMode::Slip);
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Playlist& playlist(int row) const {
        return *active_playlist(doc.snapshot().edit->tracks[static_cast<std::size_t>(row)].get());
    }
    // The region of `row` that plays source frame `src` first, if any.
    const Region* playing_from(int row, Frames src) const {
        for (const Region& r : playlist(row).regions) {
            if (r.source_offset == src) return &r;
        }
        return nullptr;
    }
    bool untouched(int row) const {
        const Playlist& p = playlist(row);
        return p.regions.size() == 1 && p.regions[0].position == kBar &&
               p.regions[0].length == 2 * kBar && p.regions[0].gain_line.empty() &&
               p.regions[0].gain_db == 0.0f;
    }
};

int test_nudge_moves_the_range_on_every_track() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 3);
    CHECK(r.c.nudge(+1, r.why));
    CHECK(r.depth() == 1);
    const Frames delta = r.c.selection().start - kFrom;
    CHECK(delta > 0 && r.c.selection().end == kTo + delta);
    for (int row = 0; row < 3; ++row) {
        // The inside part plays the same audio `delta` later; the edges stay.
        const Region* moved = r.playing_from(row, kFrom);
        CHECK(moved != nullptr && moved->position == kFrom + delta);
        CHECK(moved->length == kTo - kFrom);
        const Region* left = r.playing_from(row, kBar);
        CHECK(left != nullptr && left->position == kBar && left->end() == kFrom);
    }
    CHECK(r.c.undo(r.why));
    for (int row = 0; row < 3; ++row) CHECK(r.untouched(row));
    return 0;
}

int test_nudge_on_picked_tracks_leaves_the_others() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.select_tracks({0, 2}));
    CHECK(r.c.nudge(-1, r.why));
    CHECK(r.depth() == 1);
    CHECK(r.untouched(1));
    const Region* a = r.playing_from(0, kFrom);
    const Region* b = r.playing_from(2, kFrom);
    CHECK(a != nullptr && b != nullptr && a->position == b->position && a->position < kFrom);
    return 0;
}

int test_midi_is_left_alone_with_a_notice() {
    Rig r;
    r.c.select_range(2, kFrom, kTo, 2);
    CHECK(r.c.nudge(+1, r.why));
    CHECK(r.c.take_follow_notice().find("MIDI") != std::string::npos);
    r.c.select_range(3, kFrom, kTo, 1);
    const uint64_t rev = r.doc.snapshot().revision;
    CHECK(!r.c.nudge(+1, r.why) && r.why.find("MIDI") != std::string::npos);
    CHECK(r.doc.snapshot().revision == rev);
    return 0;
}

int test_shuffle_refuses_loudly() {
    Rig r;
    r.c.set_mode(EditMode::Shuffle);
    r.c.select_range(0, kFrom, kTo, 3);
    CHECK(!r.c.nudge(+1, r.why) && r.why.find("Shuffle") != std::string::npos);
    CHECK(r.depth() == 0);
    return 0;
}

int test_spot_refuses_and_shuffle_drags_one_region() {
    Rig r;
    r.c.set_mode(EditMode::Spot);
    r.c.select_range(0, kFrom, kTo, 3);
    CHECK(!r.c.nudge(+1, r.why) && r.why.find("Spot") != std::string::npos);
    CHECK(r.depth() == 0);

    // Shuffle keeps its own one-region drag: the other tracks are not moved.
    r.c.set_mode(EditMode::Shuffle);
    r.c.set_tool(Tool::Grab);
    r.c.select_range(0, kFrom, kTo, 3);
    const double y = r.c.view().track_height / 2;
    const double x0 = r.c.view().x_of(kFrom + kBeat);
    CHECK(r.c.press(x0, y, r.why));
    CHECK(r.c.drag().range == false);
    r.c.move(x0 + 40, y);
    r.c.release(x0 + 40, y, r.why);
    CHECK(r.untouched(1) && r.untouched(2));
    CHECK(r.playing_from(0, kFrom) == nullptr);   // nothing was cut at the range
    return 0;
}

int test_body_drag_inside_the_range_moves_every_track() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.select_range(0, kFrom, kTo, 3);
    const double th = r.c.view().track_height;
    const double y = th / 2;
    const double x0 = r.c.view().x_of(kFrom + kBeat);
    CHECK(r.c.press(x0, y, r.why));
    r.c.move(x0 + 40, y);
    CHECK(r.c.release(x0 + 40, y, r.why));
    CHECK(r.depth() == 1);
    const Region* first = r.playing_from(0, kFrom);
    CHECK(first != nullptr && first->position > kFrom);
    for (int row = 1; row < 3; ++row) {
        const Region* m = r.playing_from(row, kFrom);
        CHECK(m != nullptr && m->position == first->position);
    }
    return 0;
}

int test_clip_gain_only_inside_the_range() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 3);
    CHECK(r.c.nudge_clip_gain(-6.0f, r.why));
    CHECK(r.depth() == 1);
    for (int row = 0; row < 3; ++row) {
        const Region& g = r.playlist(row).regions[0];
        CHECK(g.gain_db == 0.0f);   // cut by the range: its line, not its level
        CHECK(EditController::clip_line_db_at(g, kBar) == 0.0f);
        CHECK(EditController::clip_line_db_at(g, (kFrom + kTo) / 2) < -5.9f);
        CHECK(EditController::clip_line_db_at(g, 2 * kBar + kBeat) == 0.0f);
    }
    CHECK(r.c.undo(r.why));
    for (int row = 0; row < 3; ++row) CHECK(r.untouched(row));

    // A range over the whole region sets its own level.
    r.c.select_range(0, 0, 4 * kBar, 2);
    CHECK(r.c.set_clip_gain(-3.0f, r.why));
    CHECK(r.playlist(0).regions[0].gain_db == -3.0f && r.playlist(0).regions[0].gain_line.empty());
    CHECK(r.playlist(1).regions[0].gain_db == -3.0f);
    CHECK(r.untouched(2));
    return 0;
}

int test_cut_and_copy_on_picked_tracks() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.select_tracks({0, 2}));
    CHECK(r.c.copy(r.why));
    CHECK(r.c.clipboard().lanes.size() == 2);
    CHECK(r.c.cut(r.why));
    CHECK(r.depth() == 1);
    CHECK(r.untouched(1));
    for (const int row : {0, 2}) {
        for (const Region& g : r.playlist(row).regions) CHECK(g.end() <= kFrom || g.position >= kTo);
    }
    CHECK((r.c.selected_tracks() == std::vector<int>{0, 2}));
    return 0;
}

}  // namespace

int main() {
    if (test_nudge_moves_the_range_on_every_track() != 0) return 1;
    if (test_nudge_on_picked_tracks_leaves_the_others() != 0) return 1;
    if (test_midi_is_left_alone_with_a_notice() != 0) return 1;
    if (test_shuffle_refuses_loudly() != 0) return 1;
    if (test_spot_refuses_and_shuffle_drags_one_region() != 0) return 1;
    if (test_body_drag_inside_the_range_moves_every_track() != 0) return 1;
    if (test_clip_gain_only_inside_the_range() != 0) return 1;
    if (test_cut_and_copy_on_picked_tracks() != 0) return 1;
    std::printf("test_range_edits: ok\n");
    return 0;
}
