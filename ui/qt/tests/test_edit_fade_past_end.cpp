// SPDX-License-Identifier: GPL-3.0-or-later
//
// F (edit.fade_selection) and D/G (fade to start / to end) when the range or
// the insertion point reaches past the audio: the part outside the region is
// clipped, so a fade-out from inside the region fades, and every refusal
// names the track and says what to do.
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
            std::fprintf(stderr, "FAIL %s:%d: %s (why: %s)\n", __FILE__, \
                         __LINE__, #cond, r.why.c_str());                \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr Frames kBar = 96000;
constexpr Frames kHalf = kBar / 2;

Region make_region(Id id, const char* name, Frames at, Frames length) {
    Region r;
    r.id = id;
    r.name = name;
    r.position = at;
    r.length = length;
    r.source_offset = at;
    r.channels = {{100, 0}};
    return r;
}

// Tracks 0-2: one region, bars [1, 3), ids 10, 20, 30.
Snapshot rig() {
    Snapshot s = make_empty_session(3, 48000);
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
        p->regions = {make_region(10 * (row + 1), "R", kBar, 2 * kBar)};
        t->playlists[0] = p;
        edit->tracks[row] = t;
    }
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc;
    EditController c;
    std::string why;
    Rig() : doc(rig()), c(doc) { c.set_viewport(1000, 200); }
    const Region* region(Id id) const { return find_region(doc.snapshot(), id); }
    bool has(const char* text) const { return why.find(text) != std::string::npos; }
    std::string name(int row) const { return doc.snapshot().edit->tracks[row]->name; }
    Id playlist(int row) const { return doc.snapshot().edit->tracks[row]->active_playlist; }
};

int test_range_from_inside_past_end() {
    Rig r;
    // Starts inside the region, ends well past the end of the audio.
    r.c.select_range(0, kBar + kHalf, 6 * kBar, 1);
    CHECK(r.c.fade_selection(r.why));
    CHECK(r.region(10)->fade_out.length == 3 * kBar - (kBar + kHalf));
    CHECK(r.region(10)->fade_in.length == 0);
    // The selection becomes the fade that was made, clipped to the region.
    CHECK(r.c.selection().start == kBar + kHalf && r.c.selection().end == 3 * kBar);
    CHECK(r.c.undo(r.why) && r.region(10)->fade_out.length == 0);

    // The same, ending exactly on the region's end.
    r.c.select_range(0, 2 * kBar, 3 * kBar, 1);
    CHECK(r.c.fade_selection(r.why) && r.region(10)->fade_out.length == kBar);
    return 0;
}

int test_range_from_region_start_past_end() {
    Rig r;
    // Starts on the region's start and reaches past the end: only the end
    // is crossed, so the whole region fades out instead of a refusal.
    r.c.select_range(0, kBar, 6 * kBar, 1);
    CHECK(r.c.fade_selection(r.why));
    CHECK(r.region(10)->fade_out.length == 2 * kBar && r.region(10)->fade_in.length == 0);
    CHECK(r.c.undo(r.why));

    // Starts before the region and ends on its end: the mirror, a fade-in.
    r.c.select_range(0, 0, 3 * kBar, 1);
    CHECK(r.c.fade_selection(r.why));
    CHECK(r.region(10)->fade_in.length == 2 * kBar && r.region(10)->fade_out.length == 0);
    return 0;
}

int test_range_crossing_both_edges_is_named() {
    Rig r;
    const uint64_t rev = r.doc.snapshot().revision;
    r.c.select_range(0, 0, 6 * kBar, 1);
    CHECK(!r.c.fade_selection(r.why));
    CHECK(r.has(r.name(0).c_str()) && r.has("covers the whole") && r.has("fade-out"));
    CHECK(r.doc.snapshot().revision == rev);
    return 0;
}

int test_range_in_empty_space() {
    Rig r;
    r.c.select_range(0, 4 * kBar, 6 * kBar, 1);
    CHECK(!r.c.fade_selection(r.why));
    CHECK(r.has("no region") && r.has(r.name(0).c_str()) && r.has("select from inside"));
    return 0;
}

int test_several_tracks_some_without_audio() {
    Rig r;
    CHECK(r.doc.submit(MoveRegion{r.playlist(1), 20, 8 * kBar}, r.why));
    r.c.select_range(0, kBar + kHalf, 6 * kBar, 3);
    CHECK(r.c.fade_selection(r.why));
    CHECK(r.region(10)->fade_out.length == kBar + kHalf);
    CHECK(r.region(30)->fade_out.length == kBar + kHalf);
    CHECK(r.region(20)->fade_out.length == 0);
    // None of them has audio there: one refusal, with the count.
    r.c.select_range(0, 4 * kBar, 6 * kBar, 3);
    CHECK(!r.c.fade_selection(r.why) && r.has("any of the 3"));
    return 0;
}

int test_range_past_session_end_and_exact_end() {
    Rig r;
    // Far past anything the session holds.
    r.c.select_range(0, 2 * kBar, 1000 * kBar, 1);
    CHECK(r.c.fade_selection(r.why) && r.region(10)->fade_out.length == kBar);
    return 0;
}

int test_insertion_point_at_and_after_the_end() {
    Rig r;
    r.c.select_track(0);
    r.c.set_insertion(3 * kBar);
    CHECK(!r.c.fade_to_end(r.why) && r.has("not inside a region") && r.has(r.name(0).c_str()));
    r.c.set_insertion(5 * kBar);
    CHECK(!r.c.fade_to_end(r.why) && r.has("not inside a region") && r.has(r.name(0).c_str()));
    CHECK(!r.c.fade_to_start(r.why) && r.has("not inside a region") && r.has(r.name(0).c_str()));
    CHECK(r.region(10)->fade_out.length == 0 && r.region(10)->fade_in.length == 0);
    // Just inside the end it fades.
    r.c.set_insertion(3 * kBar - kHalf);
    CHECK(r.c.fade_to_end(r.why) && r.region(10)->fade_out.length == kHalf);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_range_from_inside_past_end();
    failed += test_range_from_region_start_past_end();
    failed += test_range_crossing_both_edges_is_named();
    failed += test_range_in_empty_space();
    failed += test_several_tracks_some_without_audio();
    failed += test_range_past_session_end_and_exact_end();
    failed += test_insertion_point_at_and_after_the_end();
    if (failed == 0) std::printf("ui_edit_fade_past_end: ok\n");
    return failed == 0 ? 0 : 1;
}
