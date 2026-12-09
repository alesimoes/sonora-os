// SPDX-License-Identifier: GPL-3.0-or-later
//
// The profiling session (plan ui.render_performance, P1): N tracks, each
// with three automation lanes, two sends and four inserts, and the same
// session, to the byte, every time it is built.
#include <cstdio>

#include "synthetic_session.h"
#include "timeline_document.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

using namespace sonora;
using namespace sonora::ui;

namespace {

constexpr uint32_t kRate = 48000;
constexpr uint32_t kTracks = 40;

model::Snapshot build(uint32_t tracks) {
    model::Snapshot s = make_demo_session(tracks, kRate);
    add_synthetic_load(s);
    return s;
}

int every_track_carries_the_full_load() {
    const model::Snapshot s = build(kTracks);
    CHECK(s.edit->tracks.size() == kTracks);
    for (const auto& t : s.edit->tracks) {
        CHECK(static_cast<int>(t->automation.size()) == kSyntheticLanesPerTrack);
        CHECK(static_cast<int>(t->inserts.size()) == kSyntheticInsertsPerTrack);
        CHECK(static_cast<int>(t->sends.size()) == kSyntheticSendsPerTrack);
        CHECK(!t->playlists.empty() && !t->playlists[0]->regions.empty());
    }
    return 0;
}

int two_builds_are_the_same_session() {
    const model::Snapshot a = build(kTracks);
    const model::Snapshot b = build(kTracks);
    CHECK(a == b);
    const std::string da = synthetic_digest(a);
    CHECK(!da.empty());
    CHECK(da == synthetic_digest(b));
    CHECK(synthetic_digest(build(kTracks - 1)) != da);
    return 0;
}

}  // namespace

int main() {
    if (int r = every_track_carries_the_full_load()) return r;
    if (int r = two_builds_are_the_same_session()) return r;
    return 0;
}
