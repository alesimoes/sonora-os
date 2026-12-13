// SPDX-License-Identifier: GPL-3.0-or-later
//
// A whole clip dragged to another track (ADR-0375), from the controller: it
// lands at the same time unless dragged sideways, Ctrl or Alt copies, Shift
// holds the time, the destination is overwritten, a group or loop goes whole
// and stays one, each gesture is one undo step and each refusal changes
// nothing.
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "peak_source.h"
#include "theme.h"
#include "timeline_scene.h"
#include "timeline_scene_range_ghost.h"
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
// Row r's clip plays its source from origin(r): a moved clip says whose it is.
constexpr Frames kSpacing = 4 * kBar;

constexpr int kEmpty = 2;
constexpr int kStereo = 4;
constexpr int kMidi = 5;
constexpr int kFrozen = 6;

Frames origin(int row) { return kBar + row * kSpacing; }

Region make_region(Id id, Frames at, Frames length, Frames offset, Id source, int channels) {
    Region r;
    r.id = id;
    r.name = "R";
    r.position = at;
    r.length = length;
    r.source_offset = offset;
    for (int c = 0; c < channels; ++c) r.channels.push_back({source, static_cast<uint16_t>(c)});
    return r;
}

// Rows 0, 1, 3: mono, one clip [kBar, 3 * kBar) each (ids 10, 20, 40). Row
// 2: mono, empty. Row 4: stereo with a clip. Row 5: MIDI. Row 6: frozen.
// `looped`: row 0 holds a two-lap loop, 10 then 11, butted, in group 10.
Snapshot rig(bool looped) {
    Snapshot s = make_empty_session(7, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source mono;
    mono.id = 100;
    mono.path = "Audio Files/Mono.wav";
    mono.length = 40 * kBar;
    Source stereo = mono;
    stereo.id = 101;
    stereo.path = "Audio Files/Stereo.wav";
    stereo.channels = 2;
    pool->sources = {mono, stereo};
    s.sources = pool;
    s.next_id = 2000;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (int row = 0; row <= kStereo; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[static_cast<std::size_t>(row)]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        const bool st = row == kStereo;
        if (st) t->channels = 2;
        if (row != kEmpty) {
            p->regions = {make_region(10 * (row + 1), kBar, 2 * kBar, origin(row), st ? 101 : 100,
                                      st ? 2 : 1)};
        }
        if (looped && row == 0) {
            Region a = make_region(10, kBar, kBar, origin(0), 100, 1);
            Region b = make_region(11, 2 * kBar, kBar, origin(0), 100, 1);
            a.clip_group = b.clip_group = 10;
            b.loop = 1;
            p->regions = {a, b};
        }
        t->playlists[0] = p;
        edit->tracks[static_cast<std::size_t>(row)] = t;
    }
    auto midi = std::make_shared<TrackEdit>(*edit->tracks[kMidi]);
    midi->kind = TrackKind::Midi;
    edit->tracks[kMidi] = midi;
    auto frozen = std::make_shared<TrackEdit>(*edit->tracks[kFrozen]);
    auto fp = std::make_shared<Playlist>(*frozen->playlists[0]);
    fp->freeze = PlaylistFreeze{};
    frozen->playlists[0] = fp;
    edit->tracks[kFrozen] = frozen;
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc;
    EditController c{doc};
    std::string why;
    explicit Rig(bool looped = false, Tool tool = Tool::Grab) : doc(rig(looped)) {
        c.set_viewport(1000, 700);
        c.set_mode(EditMode::Slip);
        c.set_tool(tool);
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Playlist& playlist(int row) const {
        return *active_playlist(doc.snapshot().edit->tracks[static_cast<std::size_t>(row)].get());
    }
    // The region of `row` playing `row_from`'s clip, null when none.
    const Region* from(int row, int row_from) const {
        for (const Region& r : playlist(row).regions) {
            if (r.source_offset == origin(row_from)) return &r;
        }
        return nullptr;
    }
    bool untouched(int row) const {
        const Playlist& p = playlist(row);
        return p.regions.size() == 1 && p.regions[0].position == kBar &&
               p.regions[0].source_offset == origin(row);
    }
    // In the clip's body: the lower half, away from its edges.
    double y_of(int row) const { return c.view().y_of_track(row) + c.view().track_height * 0.75; }
    double x_mid() const { return c.view().x_of(2 * kBar); }
    // Press on row 0's clip, drag to `row` (dx px sideways), drop.
    bool drag_to(int row, double dx = 0) {
        const double x = x_mid();
        if (!c.press(x, y_of(0), why)) return false;
        c.move(x + dx, y_of(row));
        return c.release(x + dx, y_of(row), why);
    }
};

int test_move_keeps_the_time_and_is_one_undo() {
    Rig r;
    CHECK(r.drag_to(kEmpty));
    CHECK(r.depth() == 1);
    CHECK(r.playlist(0).regions.empty());
    const Region* m = r.from(kEmpty, 0);
    CHECK(m != nullptr && m->position == kBar && m->length == 2 * kBar);
    CHECK(r.c.selection().region == m->id);
    CHECK(r.c.undo(r.why));
    CHECK(r.untouched(0) && r.playlist(kEmpty).regions.empty());
    return 0;
}

int test_ctrl_or_alt_copies() {
    for (const bool alt : {false, true}) {
        Rig r;
        if (alt) r.c.set_drag_keys(true, false);
        else r.c.set_free_values(true);
        CHECK(r.drag_to(kEmpty));
        CHECK(r.depth() == 1 && r.untouched(0));
        const Region* m = r.from(kEmpty, 0);
        CHECK(m != nullptr && m->position == kBar);
    }
    // A copy along its own row, later: the original stays, the copy lands.
    Rig s;
    s.c.set_free_values(true);
    const double x = s.x_mid();
    CHECK(s.c.press(x, s.y_of(0), s.why));
    s.c.move(x + 200, s.y_of(0));
    CHECK(s.c.release(x + 200, s.y_of(0), s.why));
    CHECK(s.depth() == 1 && s.playlist(0).regions.size() == 2);
    return 0;
}

int test_sideways_moves_in_time_and_shift_holds_it() {
    Rig r;
    CHECK(r.drag_to(kEmpty, 100));
    const Region* m = r.from(kEmpty, 0);
    CHECK(m != nullptr && m->position > kBar);
    // Inside the dead zone the time is held exactly.
    Rig d;
    CHECK(d.drag_to(kEmpty, 4));
    CHECK(d.from(kEmpty, 0) != nullptr && d.from(kEmpty, 0)->position == kBar);
    Rig s;
    s.c.set_drag_keys(false, true);
    CHECK(s.drag_to(kEmpty, 100));
    CHECK(s.from(kEmpty, 0) != nullptr && s.from(kEmpty, 0)->position == kBar);
    return 0;
}

int test_destination_is_overwritten() {
    Rig r;
    CHECK(r.drag_to(1));
    CHECK(r.depth() == 1 && r.from(1, 1) == nullptr);
    CHECK(r.from(1, 0) != nullptr && r.from(1, 0)->position == kBar);
    CHECK(r.c.undo(r.why));
    CHECK(r.untouched(0) && r.untouched(1));
    return 0;
}

int test_smart_tool_body_drags_too() {
    Rig r(false, Tool::Smart);
    CHECK(r.drag_to(kEmpty));
    CHECK(r.depth() == 1 && r.from(kEmpty, 0) != nullptr);
    return 0;
}

int test_refusals_change_nothing_and_say_why() {
    struct Case {
        int row;
        EditMode mode;
        const char* word;
    };
    const Case cases[] = {{kStereo, EditMode::Slip, "stereo"},
                          {kMidi, EditMode::Slip, "MIDI"},
                          {kFrozen, EditMode::Slip, "frozen"},
                          {kEmpty, EditMode::Shuffle, "Shuffle"}};
    for (const Case& k : cases) {
        Rig r;
        r.c.set_mode(k.mode);
        CHECK(!r.drag_to(k.row));
        CHECK(r.why.find(k.word) != std::string::npos);
        CHECK(r.why.find("Nothing was moved") != std::string::npos);
        CHECK(r.depth() == 0 && r.untouched(0));
    }
    return 0;
}

int test_loop_goes_whole_and_stays_a_loop() {
    for (const bool copy : {false, true}) {
        Rig r(true);
        r.c.set_free_values(copy);
        CHECK(r.drag_to(kEmpty));
        CHECK(r.depth() == 1);
        const Playlist& p = r.playlist(kEmpty);
        CHECK(p.regions.size() == 2);
        CHECK(p.regions[0].clip_group != 0 && p.regions[0].clip_group == p.regions[1].clip_group);
        CHECK(r.playlist(0).regions.size() == (copy ? 2u : 0u));
        CHECK(r.c.undo(r.why));
        CHECK(r.playlist(kEmpty).regions.empty() && r.playlist(0).regions.size() == 2);
    }
    return 0;
}

int test_drag_in_the_hand_names_its_row() {
    Rig r;
    const double x = r.x_mid();
    CHECK(r.c.press(x, r.y_of(0), r.why));
    r.c.move(x, r.y_of(kEmpty));
    CHECK(r.c.drag().moved && r.c.drag().row_to == kEmpty && r.c.drag().off_row());
    r.c.set_free_values(true);
    r.c.set_drag_keys(false, false);   // as SessionModel::setPointerModifiers does
    CHECK(r.c.drag().copy);
    r.c.cancel_drag();
    CHECK(r.c.release(x, r.y_of(kEmpty), r.why));
    CHECK(r.depth() == 0 && r.untouched(0));
    return 0;
}

int test_ghost_outlines_every_piece_on_the_row() {
    Rig r(true);
    const double x = r.x_mid();
    CHECK(r.c.press(x, r.y_of(0), r.why));
    r.c.move(x, r.y_of(kEmpty));
    Scene s;
    draw_region_ghost(r.doc.snapshot(), r.c.view(), r.c.selection(), r.c.drag(), s);
    int fills = 0;
    const double top = r.c.view().y_of_track(kEmpty), h = r.c.view().row_h(kEmpty);
    for (const SceneRect& q : s.rects) {
        if (q.argb != theme::kSelectionFill) continue;
        ++fills;
        CHECK(std::abs(q.y - top) < 0.5 && std::abs(q.h - h) < 0.5);
    }
    CHECK(fills == 2);   // both laps of the loop
    return 0;
}

int test_copy_of_a_loop_along_its_row_by_less_than_a_lap() {
    Rig r(true);
    r.c.set_free_values(true);
    const double x = r.x_mid();
    const double dx = (kBar / 2) / r.c.view().fpp;
    CHECK(r.c.press(x, r.y_of(0), r.why));
    r.c.move(x + dx, r.y_of(0));
    CHECK(r.c.release(x + dx, r.y_of(0), r.why));
    CHECK(r.depth() == 1);
    return 0;
}

int test_pointer_above_the_tracks_is_no_destination() {
    Rig r;
    const double x = r.x_mid();
    CHECK(r.c.press(x, r.y_of(1), r.why));
    r.c.move(x, r.c.view().y_of_track(0) - 5);
    CHECK(r.c.drag().row_to == 1 && !r.c.drag().off_row());
    CHECK(r.c.release(x, r.c.view().y_of_track(0) - 5, r.why));
    CHECK(r.depth() == 0 && r.untouched(0) && r.untouched(1));
    // A range drag too: the rulers are not track 0.
    Rig g;
    g.c.select_range(1, kBar + kBar / 2, 2 * kBar + kBar / 2, 1);
    CHECK(g.c.press(x, g.y_of(1), g.why));
    CHECK(g.c.drag().range);
    g.c.move(x, g.c.view().y_of_track(0) - 5);
    CHECK(g.c.drag().row_to == 1);
    CHECK(g.c.release(x, g.c.view().y_of_track(0) - 5, g.why));
    CHECK(g.depth() == 0 && g.untouched(0) && g.untouched(1));
    return 0;
}

// The outline is drawn over the destination's clips, in the scene's `top`
// layer, never under them.
int test_ghost_lands_in_top_over_the_destination() {
    Rig r;
    const double x = r.x_mid();
    CHECK(r.c.press(x, r.y_of(0), r.why));
    r.c.move(x, r.y_of(1));   // row 1 has a clip under the landing
    SyntheticPeakSource peaks(kRate, 120.0);
    Scene s;
    build_timeline_scene(r.doc.snapshot(), r.c.view(), r.c.selection(), r.c.drag(), false,
                         GridValue{}, peaks, s);
    const double top = r.c.view().y_of_track(1);
    int in_top = 0, below = 0;
    for (const SceneRect& q : s.top) {
        if (q.argb == theme::kSelectionFill && std::abs(q.y - top) < 0.5) ++in_top;
    }
    for (const SceneRect& q : s.rects) {
        if (q.argb == theme::kSelectionFill && std::abs(q.y - top) < 0.5) ++below;
    }
    CHECK(in_top == 1 && below == 0);
    return 0;
}

}  // namespace

int main() {
    if (test_ghost_lands_in_top_over_the_destination() != 0) return 1;
    if (test_ghost_outlines_every_piece_on_the_row() != 0) return 1;
    if (test_copy_of_a_loop_along_its_row_by_less_than_a_lap() != 0) return 1;
    if (test_pointer_above_the_tracks_is_no_destination() != 0) return 1;
    if (test_move_keeps_the_time_and_is_one_undo() != 0) return 1;
    if (test_ctrl_or_alt_copies() != 0) return 1;
    if (test_sideways_moves_in_time_and_shift_holds_it() != 0) return 1;
    if (test_destination_is_overwritten() != 0) return 1;
    if (test_smart_tool_body_drags_too() != 0) return 1;
    if (test_refusals_change_nothing_and_say_why() != 0) return 1;
    if (test_loop_goes_whole_and_stays_a_loop() != 0) return 1;
    if (test_drag_in_the_hand_names_its_row() != 0) return 1;
    std::printf("test_edit_region_drag: ok\n");
    return 0;
}
