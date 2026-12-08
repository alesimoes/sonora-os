// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's delay-compensation sizing (ADR-0012 §7.3, amendment
// 2026-12-08). Regression: with 256 tracks and a pool of 128 delay lines, a
// mix where one track carries an insert left every track edge past the
// 128th undelayed, and the UI showed the whole need as "samples short: the
// inserts need more than the maximum". Sized by pdc_limits(), every track's
// edge into the bus gets a line and nothing is short.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "sonora/pdc_limits.h"
#include "sonora/plan_graph.h"
#include "sonora/playback_plan.h"

#define CHECK(c)                                                                  \
    do {                                                                          \
        if (!(c)) {                                                               \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

namespace {

constexpr uint32_t kTracks = 256;
constexpr uint32_t kBuses = 32;
// The Master Finisher's Live latency at 48 kHz, one of the longest chains
// a native plug-in reports.
constexpr uint32_t kChainLatency = 640;

sonora::Compensation compensate_one_chain(uint32_t lines, uint32_t max_delay) {
    std::vector<sonora::ChainBinding> chains(kTracks);
    chains[0].active = true;
    chains[0].chain_id = 100;
    chains[0].channel_slot = 0;
    // Without a node state the layout leaves the chain unbound, at latency 0,
    // and there is nothing to compensate.
    chains[0].node_state = 0;
    chains[0].latency_frames = kChainLatency;
    sonora::PlanSizes sizes;
    sizes.tracks = kTracks;
    sizes.nodes = sonora::graph_nodes(kTracks, 1);
    sizes.edges = sonora::graph_edges(kTracks, 1);
    sonora::PlaybackPlan* p = sonora::create_plan(sizes);
    p->chunk_frames = 256;
    for (uint32_t t = 0; t < kTracks; ++t) {
        p->tracks[t].engine_track = t;
        p->tracks[t].channels = 1;
    }
    sonora::layout_track_graph(*p, chains.data());
    sonora::DelayLinePool pool(lines);
    std::vector<uint32_t> shortfall(kTracks, 0);
    const sonora::Compensation c = sonora::compensate(*p, max_delay, pool, shortfall.data());
    sonora::destroy_plan(p);
    return c;
}

int test_old_pool_ran_short() {
    const sonora::Compensation c = compensate_one_chain(128, 16384);
    CHECK(c.undelayed_edges == kTracks - 1 - 128);
    CHECK(c.shortfall_frames == kChainLatency);
    return 0;
}

int test_every_track_aligned() {
    const sonora::PdcLimits l = sonora::pdc_limits(48000, kTracks, kBuses);
    const sonora::Compensation c = compensate_one_chain(l.max_delayed_edges, l.max_delay_frames);
    CHECK(c.compensation_frames == kChainLatency);
    CHECK(c.undelayed_edges == 0);
    CHECK(c.clamped_edges == 0);
    CHECK(c.shortfall_frames == 0);
    return 0;
}

int test_sizing() {
    const sonora::PdcLimits a = sonora::pdc_limits(48000, kTracks, kBuses);
    CHECK(a.max_delay_frames >= 4 * 16384u);
    CHECK(a.max_delayed_edges >= kTracks + kBuses);
    CHECK(sonora::pdc_limits(44100, kTracks, kBuses).max_delay_frames == a.max_delay_frames);
    CHECK(sonora::pdc_limits(96000, kTracks, kBuses).max_delay_frames == 2 * a.max_delay_frames);
    CHECK(sonora::pdc_limits(192000, kTracks, kBuses).max_delay_frames == 4 * a.max_delay_frames);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_old_pool_ran_short();
    failed += test_every_track_aligned();
    failed += test_sizing();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return EXIT_FAILURE;
    }
    std::puts("pdc_limits: ok");
    return EXIT_SUCCESS;
}
