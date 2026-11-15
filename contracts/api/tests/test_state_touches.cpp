// SPDX-License-Identifier: GPL-3.0-or-later
//
// State block layout 9 (ADR-0012 checklist 5): the plug-in touches the
// session could not record reach a reader. Each insert's unmapped touches
// and each track's lost touches travel outside the seqlock like the other
// insert counters: a publish that changes one stores it, and both the
// per-track read and the whole-frame read return it.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"

using namespace sonora::api;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

constexpr uint32_t kTracks = 3;

void layout_is_nine() { CHECK(kStateLayoutVersion == 9); }

void a_fresh_block_counts_nothing() {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, 10'000'000));
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    for (uint32_t t = 0; t < kTracks; ++t) {
        const TrackSnapshot s = v.track(t);
        CHECK(s.touches_lost == 0);
        for (const InsertSnapshot& in : s.inserts) CHECK(in.touches_unmapped == 0);
    }
}

void counts_reach_both_reads() {
    StateBlockMemory mem(kTracks);
    StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), kTracks, kTracks, 10'000'000));
    StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));

    TransportFields tf;
    std::vector<TrackFields> tracks(kTracks);
    std::vector<float> peaks(kTracks, 0.0f);
    tracks[1].touches_lost = 5;
    tracks[1].inserts[2].touches_unmapped = 7;
    tracks[2].inserts[9].touches_unmapped = 1;
    w.publish(tf, tracks.data(), peaks.data());

    const TrackSnapshot b = v.track(1);
    CHECK(!b.stale);
    CHECK(b.touches_lost == 5);
    CHECK(b.inserts[2].touches_unmapped == 7);
    CHECK(b.inserts[0].touches_unmapped == 0);
    CHECK(v.track(0).touches_lost == 0);
    CHECK(v.track(2).inserts[9].touches_unmapped == 1);

    // A publish that leaves them alone keeps them; one that raises them
    // stores the new figure; a new session's 0 is stored too.
    w.publish(tf, tracks.data(), peaks.data());
    CHECK(v.track(1).touches_lost == 5);
    tracks[1].touches_lost = 6;
    tracks[1].inserts[2].touches_unmapped = 9;
    w.publish(tf, tracks.data(), peaks.data());
    StateFrame f;
    v.frame(f);
    CHECK(f.tracks.size() == kTracks);
    CHECK(f.tracks[1].touches_lost == 6);
    CHECK(f.tracks[1].inserts[2].touches_unmapped == 9);
    CHECK(f.tracks[2].inserts[9].touches_unmapped == 1);
    tracks[1].touches_lost = 0;
    tracks[1].inserts[2].touches_unmapped = 0;
    w.publish(tf, tracks.data(), peaks.data());
    CHECK(v.track(1).touches_lost == 0);
    CHECK(v.track(1).inserts[2].touches_unmapped == 0);
}

}  // namespace

int main() {
    layout_is_nine();
    a_fresh_block_counts_nothing();
    counts_reach_both_reads();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
