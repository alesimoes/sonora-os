// SPDX-License-Identifier: GPL-3.0-or-later
//
// peak_chunk_demand() against the definition it replaced in build_plan():
// chunk_demand_at() asked at 0 and at each segment's four window positions,
// the largest kept. The same number for tracks cut together, tracks cut
// apart, crossfaded and stacked segments, windows shorter and longer than a
// segment, and no window at all.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "sonora/plan_demand.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

using sonora::PlanSegment;
using Tracks = std::vector<std::vector<PlanSegment>>;

uint64_t reference(const Tracks& tracks, int64_t w, uint32_t chunk) {
    uint64_t peak = sonora::chunk_demand_at(tracks, 0, w, chunk);
    for (const auto& segs : tracks) {
        for (const PlanSegment& s : segs) {
            for (const int64_t p : {s.start, s.start - w + 1, s.end - w, s.end - 1}) {
                if (p >= 0) peak = std::max(peak, sonora::chunk_demand_at(tracks, p, w, chunk));
            }
        }
    }
    return peak;
}

// Deterministic: the same documents on every run and every machine.
struct Lcg {
    uint64_t state;
    uint32_t next(uint32_t below) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<uint32_t>(state >> 33) % below;
    }
};

PlanSegment seg(int64_t start, int64_t end, uint16_t channels) {
    PlanSegment s;
    s.start = start;
    s.end = end;
    s.channels = channels;
    return s;
}

// Starts and ends never decrease along the track, as flatten_track leaves
// them. `overlap` lets a segment begin before the one before it ends (a
// crossfade, or regions stacked on a playlist).
std::vector<PlanSegment> random_track(Lcg& r, int count, int64_t max_len, int64_t max_gap,
                                      bool overlap) {
    std::vector<PlanSegment> out;
    int64_t start = r.next(1000);
    int64_t last_end = 0;
    for (int i = 0; i < count; ++i) {
        const int64_t len = 1 + r.next(static_cast<uint32_t>(max_len));
        const int64_t end = std::max(start + len, last_end);
        out.push_back(seg(start, end, static_cast<uint16_t>(1 + r.next(2))));
        last_end = end;
        const int64_t step = overlap ? r.next(static_cast<uint32_t>(len + max_gap + 1))
                                     : len + r.next(static_cast<uint32_t>(max_gap + 1));
        start += std::min(step, end - start + max_gap);
    }
    return out;
}

int test_by_hand() {
    // One mono segment of 10 frames, chunk 4, window 6: the window whole
    // inside it needs ceil(6 / 4) + 1 = 3 chunks.
    Tracks one{{seg(100, 110, 1)}};
    CHECK(sonora::peak_chunk_demand(one, 6, 4) == 3);
    // A window longer than it takes it whole: ceil(10 / 4) + 1 = 4.
    CHECK(sonora::peak_chunk_demand(one, 64, 4) == 4);
    // Stereo doubles it; a second track adds its own.
    Tracks two{{seg(100, 110, 2)}, {seg(104, 114, 1)}};
    CHECK(sonora::peak_chunk_demand(two, 64, 4) == 12);
    CHECK(sonora::peak_chunk_demand(Tracks{}, 64, 4) == 0);
    CHECK(sonora::peak_chunk_demand(Tracks{{}, {}}, 64, 4) == 0);
    CHECK(sonora::peak_chunk_demand(one, 0, 4) == 0);
    CHECK(reference(one, 0, 4) == 0);
    return 0;
}

int test_against_the_definition() {
    Lcg r{20261129};
    int cases = 0;
    for (const uint32_t chunk : {1u, 7u, 256u, 4096u}) {
        for (const int64_t w : {int64_t{1}, int64_t{2}, int64_t{50}, int64_t{4800}, int64_t{100000}}) {
            for (const bool overlap : {false, true}) {
                for (const bool together : {false, true}) {
                    Tracks tracks;
                    const int n = 1 + static_cast<int>(r.next(6));
                    for (int t = 0; t < n; ++t) {
                        if (together && t > 0) {
                            tracks.push_back(tracks.front());
                        } else {
                            tracks.push_back(random_track(r, static_cast<int>(r.next(40)),
                                                          1 + r.next(9000), r.next(3000), overlap));
                        }
                    }
                    const uint64_t want = reference(tracks, w, chunk);
                    const uint64_t got = sonora::peak_chunk_demand(tracks, w, chunk);
                    if (got != want) {
                        std::fprintf(stderr,
                                     "  chunk %u window %lld overlap %d together %d: %llu, the "
                                     "definition says %llu\n",
                                     chunk, static_cast<long long>(w), overlap, together,
                                     static_cast<unsigned long long>(got),
                                     static_cast<unsigned long long>(want));
                        return 1;
                    }
                    ++cases;
                }
            }
        }
    }
    std::printf("peak chunk demand: %d random documents agree with the definition\n", cases);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_by_hand();
    failed += test_against_the_definition();
    if (failed != 0) return 1;
    std::printf("plan demand: ok\n");
    return 0;
}
