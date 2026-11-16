// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's track capacity is not the document's track count (ADR-0271):
// a new document starts with one track per capture channel, and an engine
// track past the document's cannot be armed, so it never records a file no
// track shows.
#include <cstdio>
#include <string>

#include "sonora/closed_take.h"
#include "sonora/session.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

sonora::SessionConfig config(int capacity, int initial) {
    sonora::SessionConfig cfg;
    cfg.dir = "test_track_capacity_document_unused";
    cfg.track_count = capacity;
    cfg.initial_tracks = initial;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 1024;
    cfg.playback.window_seconds = 0.05;
    return cfg;
}

int test_document_starts_with_the_inputs() {
    sonora::Session s(config(32, 10));
    CHECK(s.tracks().size() == 32);
    CHECK(s.config().document_tracks() == 10);
    const sonora::model::Snapshot doc = sonora::engine_document(s);
    CHECK(doc.edit->tracks.size() == 10);
    CHECK(doc.edit->tracks[9]->name == s.tracks()[9]->name());
    return 0;
}

int test_unset_initial_is_every_track() {
    sonora::Session s(config(6, 0));
    CHECK(sonora::engine_document(s).edit->tracks.size() == 6);
    sonora::Session over(config(4, 9));
    CHECK(over.config().document_tracks() == 4);
    return 0;
}

int test_idle_engine_track_refuses_arm() {
    sonora::Session s(config(32, 3));
    const sonora::model::Snapshot doc = sonora::engine_document(s);
    std::string why;
    CHECK(sonora::may_arm_track(doc, 2, why));
    CHECK(!sonora::may_arm_track(doc, 3, why));
    CHECK(why == "there is no track 4");
    return 0;
}

}  // namespace

int main() {
    if (test_document_starts_with_the_inputs() != 0) return 1;
    if (test_unset_initial_is_every_track() != 0) return 1;
    if (test_idle_engine_track_refuses_arm() != 0) return 1;
    std::printf("track_capacity_document: ok\n");
    return 0;
}
