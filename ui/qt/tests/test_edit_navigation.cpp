// SPDX-License-Identifier: GPL-3.0-or-later
//
// Keyboard navigation of the edit cursor (ADR-0295): Tab / Ctrl+Tab to the
// next / previous clip boundary on the selected tracks, collapsing a range,
// paging the view, calling the locator, refusing at the last boundary; and
// recall by memory-location number, in the Memory Locations window's order.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "edit_navigation.h"
#include "sonora/model/session_file.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            return 1;                                                                 \
        }                                                                             \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;

// Track 0: clips [1000, 2000) and [5000, 6000). Track 1: [3000, 4000).
// Track 2: empty.
Snapshot three_tracks() {
    Snapshot s = make_empty_session(3, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.path = "Audio Files/Take 1.wav";
    take.length = 100000;
    pool->sources.push_back(take);
    s.sources = pool;
    s.next_id = 200;
    auto edit = std::make_shared<EditState>(*s.edit);
    const auto fill = [&](int track, std::vector<std::pair<Frames, Frames>> spans, Id first_id) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[static_cast<std::size_t>(track)]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        Id id = first_id;
        for (const auto& sp : spans) {
            Region r;
            r.id = id++;
            r.name = "R";
            r.position = sp.first;
            r.length = sp.second;
            r.source_offset = sp.first;
            r.channels = {{100, 0}};
            p->regions.push_back(r);
        }
        t->playlists[0] = p;
        edit->tracks[static_cast<std::size_t>(track)] = t;
    };
    fill(0, {{1000, 1000}, {5000, 1000}}, 10);
    fill(1, {{3000, 1000}}, 20);
    s.edit = edit;
    return s;
}

int test_walk_all_tracks() {
    ModelDocument doc(three_tracks());
    EditController c(doc);
    c.set_viewport(1000, 400);
    std::vector<Frames> located;
    c.set_locator([&located](Frames f) { located.push_back(f); });
    std::string why;
    c.select_tracks({0, 1, 2});
    c.set_insertion(0);

    // Every track selected: all of them look.
    const Frames forward[] = {1000, 2000, 3000, 4000, 5000, 6000};
    for (const Frames f : forward) {
        CHECK(c.go_next_clip_boundary(why));
        CHECK(c.selection().insertion == f && !c.selection().has_range());
    }
    CHECK(located.size() == 6 && located.back() == 6000);
    // The last boundary: nothing moves, the locator is not called.
    why.clear();
    CHECK(!c.go_next_clip_boundary(why));
    CHECK(why == "No further clip boundary");
    CHECK(c.selection().insertion == 6000 && located.size() == 6);

    for (const Frames f : {5000, 4000, 3000, 2000, 1000}) {
        CHECK(c.go_prev_clip_boundary(why));
        CHECK(c.selection().insertion == f);
    }
    why.clear();
    CHECK(!c.go_prev_clip_boundary(why));
    CHECK(why == "No further clip boundary");
    CHECK(c.selection().insertion == 1000);
    return 0;
}

int test_selected_tracks_and_range() {
    ModelDocument doc(three_tracks());
    EditController c(doc);
    c.set_viewport(1000, 400);
    std::string why;

    // Only the selected track looks.
    c.select_track(1);
    c.set_insertion(0);
    CHECK(c.go_next_clip_boundary(why) && c.selection().insertion == 3000);
    CHECK(c.go_next_clip_boundary(why) && c.selection().insertion == 4000);
    CHECK(!c.go_next_clip_boundary(why));
    // An empty track has no boundary at all.
    c.select_track(2);
    CHECK(!c.go_next_clip_boundary(why) && !c.go_prev_clip_boundary(why));

    // Next starts from the range's end, previous from its start, and the
    // range collapses to the insertion point.
    c.select_track(0);
    c.select_range(0, 1500, 5000);
    CHECK(c.go_next_clip_boundary(why));
    CHECK(c.selection().insertion == 6000 && !c.selection().has_range());
    c.select_range(0, 1500, 5000);
    CHECK(c.go_prev_clip_boundary(why));
    CHECK(c.selection().insertion == 1000 && !c.selection().has_range());
    return 0;
}

int test_view_pages() {
    ModelDocument doc(three_tracks());
    EditController c(doc);
    c.set_viewport(100, 400);
    std::string why;
    // Zoomed in so 6000 frames is far off screen (100 px of 12 frames each).
    c.zoom_by(0.01, 0);
    CHECK(c.view().fpp < 100.0);
    c.set_insertion(5000);
    CHECK(c.view().x_of(6000) > 100);
    CHECK(c.go_next_clip_boundary(why));
    CHECK(c.selection().insertion == 6000);
    const double x = c.view().x_of(6000);
    CHECK(x >= 0 && x <= 100);
    return 0;
}

// What the scroll bar and the middle-button pan drive (ADR-0300).
int test_scroll_to_frame_and_pan() {
    ModelDocument doc(three_tracks());
    EditController c(doc);
    c.set_viewport(1000, 400);
    c.scroll_to_frame(-5);
    CHECK(c.view().scroll == 0);
    c.scroll_to_frame(70000);
    CHECK(c.view().scroll == 70000);
    c.scroll_by(-10, 0);
    CHECK(c.view().scroll == 70000 - 10 * c.view().fpp);
    c.scroll_by(-1e9, 0);
    CHECK(c.view().scroll == 0);
    return 0;
}

int test_recall_by_number() {
    ModelDocument doc(three_tracks());
    EditController c(doc);
    c.set_viewport(1000, 400);
    std::vector<Frames> located;
    c.set_locator([&located](Frames f) { located.push_back(f); });
    std::string why;
    CHECK(c.add_marker("A", {1000, 0}, why));
    CHECK(c.add_marker("B", {3000, 500}, why));
    CHECK(c.add_marker("C", {5000, 0}, why));
    const MarkerList& list = *c.snapshot().edit->markers;

    // The helper is the window's order: number N is row N - 1.
    CHECK(marker_for_number(list, 0) == nullptr);
    CHECK(marker_for_number(list, 1) == &list.markers[0]);
    CHECK(marker_for_number(list, 3) == &list.markers[2]);
    CHECK(marker_for_number(list, 4) == nullptr);

    CHECK(c.recall_marker_number(2, why));
    CHECK(c.selection().start == 3000 && c.selection().end == 3500);
    CHECK(located.size() == 1 && located[0] == 3000);

    why.clear();
    CHECK(!c.recall_marker_number(9, why));
    CHECK(why == "No memory location 9");
    CHECK(located.size() == 1);   // a refusal locates nowhere
    CHECK(c.selection().start == 3000);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_walk_all_tracks();
    failed += test_selected_tracks_and_range();
    failed += test_view_pages();
    failed += test_scroll_to_frame_and_pan();
    failed += test_recall_by_number();
    if (failed == 0) std::printf("ui_edit_navigation: ok\n");
    return failed == 0 ? 0 : 1;
}
