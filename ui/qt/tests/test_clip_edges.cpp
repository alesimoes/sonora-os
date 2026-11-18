// SPDX-License-Identifier: GPL-3.0-or-later
//
// clip_edge_after / clip_edge_before (ADR-0295): the boundaries Tab and
// Ctrl+Tab walk, over the playlists given. Strict at an edge, several
// tracks, empty and null playlists, abutting and overlapping clips.
#include <cstdio>
#include <vector>

#include "clip_edges.h"

using namespace sonora::ui;
using namespace sonora::model;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            return 1;                                                                 \
        }                                                                             \
    } while (0)

namespace {

Playlist list_of(std::vector<std::pair<Frames, Frames>> spans) {
    Playlist p;
    Id id = 1;
    for (const auto& s : spans) {
        Region r;
        r.id = id++;
        r.position = s.first;
        r.length = s.second;
        p.regions.push_back(r);
    }
    return p;
}

int test_one_track() {
    const Playlist p = list_of({{100, 50}, {300, 100}});
    const std::vector<const Playlist*> l{&p};
    CHECK(clip_edge_after(l, 0) == 100);
    // Strict: standing on an edge goes to the next one.
    CHECK(clip_edge_after(l, 100) == 150);
    CHECK(clip_edge_after(l, 150) == 300);
    CHECK(clip_edge_after(l, 399) == 400);
    CHECK(!clip_edge_after(l, 400).has_value());
    CHECK(clip_edge_before(l, 1000) == 400);
    CHECK(clip_edge_before(l, 400) == 300);
    CHECK(clip_edge_before(l, 300) == 150);
    CHECK(clip_edge_before(l, 101) == 100);
    CHECK(!clip_edge_before(l, 100).has_value());
    return 0;
}

int test_several_tracks_and_gaps() {
    const Playlist a = list_of({{100, 50}});
    const Playlist b = list_of({{120, 10}, {500, 20}});
    const Playlist empty;
    const std::vector<const Playlist*> l{&a, &empty, nullptr, &b};
    CHECK(clip_edge_after(l, 100) == 120);
    CHECK(clip_edge_after(l, 130) == 150);
    CHECK(clip_edge_after(l, 150) == 500);
    CHECK(clip_edge_before(l, 500) == 150);
    CHECK(clip_edge_before(l, 150) == 130);
    CHECK(!clip_edge_after({&empty}, 0).has_value());
    CHECK(!clip_edge_before({&empty}, 100).has_value());
    CHECK(!clip_edge_after({}, 0).has_value());
    return 0;
}

int test_abutting_and_overlapping() {
    // Abutting clips share an edge, which is one boundary, not two.
    const Playlist abut = list_of({{0, 100}, {100, 100}});
    CHECK(clip_edge_after({&abut}, 0) == 100);
    CHECK(clip_edge_after({&abut}, 100) == 200);
    // Overlapping clips on two tracks interleave their edges.
    const Playlist x = list_of({{0, 100}});
    const Playlist y = list_of({{50, 100}});
    const std::vector<const Playlist*> l{&x, &y};
    CHECK(clip_edge_after(l, 0) == 50);
    CHECK(clip_edge_after(l, 50) == 100);
    CHECK(clip_edge_after(l, 100) == 150);
    CHECK(clip_edge_before(l, 150) == 100);
    CHECK(clip_edge_before(l, 100) == 50);
    CHECK(clip_edge_before(l, 50) == 0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_one_track();
    failed += test_several_tracks_and_gaps();
    failed += test_abutting_and_overlapping();
    if (failed == 0) std::printf("ui_clip_edges: ok\n");
    return failed == 0 ? 0 : 1;
}
