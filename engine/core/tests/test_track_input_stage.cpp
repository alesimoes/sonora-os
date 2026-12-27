// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0387: the input trim and the phase switch act on a track's source
// before its strip filters, from the same packed word; a row that takes
// another track starts at that track's settings; a track that plays its
// freeze passes them by; none of it touches the heap.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/dsp/track_filter_bank.h"
#include "sonora/dsp/track_input_stage.h"
#include "sonora/session.h"

namespace sonora {
struct SessionTestAccess {
    static void filter(Session& s, uint32_t e, bool stereo, float* const out[2], uint32_t n) {
        s.filter_source(*s.plans().current(), e, stereo, out, n);
    }
};
}  // namespace sonora

namespace {

using namespace sonora;
using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;

constexpr uint32_t kBlock = 256;

SessionConfig config() {
    SessionConfig cfg;
    cfg.dir = "test_track_input_stage_unused";
    cfg.track_count = 1;
    cfg.sample_rate = 48000;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = kBlock;
    return cfg;
}

// A plan of one track that is document track `id`.
bool show(Session& s, uint64_t id, bool frozen) {
    PlanSizes sizes;
    sizes.tracks = 1;
    sizes.track_mix = 1;
    PlaybackPlan* p = create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->tracks[0].engine_track = 0;
    p->tracks[0].channels = 1;
    p->track_mix[0].track = id;
    p->track_mix[0].frozen = frozen;
    return playback_test::publish_plan(s, p);
}

float source(uint32_t i) { return static_cast<float>(0.3 * std::sin(0.05 * i)); }

std::vector<float> one_block(Session& s, bool& clean) {
    std::vector<float> x(kBlock), side(kBlock);
    for (uint32_t i = 0; i < kBlock; ++i) x[i] = source(i);
    float* const out[2] = {x.data(), side.data()};
    reset_heap_counts();
    t_counting = true;
    SessionTestAccess::filter(s, 0, false, out, kBlock);
    t_counting = false;
    clean = heap_untouched();
    return x;
}

int test_before_the_filters() {
    Session s(config());
    CHECK(show(s, 7, false));
    dsp::TrackFilterParams f;
    f.hp_on = true;
    f.hp_hz = 200.0f;
    s.tracks()[0]->set_filters(dsp::pack_track_filters(f) | dsp::pack_track_input({6.0f, true}));
    bool clean = false;
    const std::vector<float> got = one_block(s, clean);
    CHECK(clean);
    const double gain = -std::pow(10.0, 6.0f / 20.0);
    std::vector<float> want(kBlock);
    for (uint32_t i = 0; i < kBlock; ++i) want[i] = static_cast<float>(source(i) * gain);
    dsp::TrackFilterBank bank(48000.0);
    bank.set_target(f);
    bank.snap();
    float* planes[1] = {want.data()};
    bank.process(planes, 1, kBlock);
    CHECK(std::memcmp(got.data(), want.data(), kBlock * sizeof(float)) == 0);
    return 0;
}

int test_a_freeze_passes_them_by() {
    Session s(config());
    CHECK(show(s, 7, true));
    s.tracks()[0]->set_filters(dsp::pack_track_input({6.0f, true}));
    bool clean = false;
    const std::vector<float> got = one_block(s, clean);
    CHECK(clean);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(got[i] == source(i));
    return 0;
}

// No ramp from the last track's inverted level into this one's.
int test_another_track_on_the_row_starts_at_its_own() {
    Session s(config());
    CHECK(show(s, 7, false));
    s.tracks()[0]->set_filters(dsp::pack_track_input({0.0f, true}));
    bool clean = false;
    CHECK(one_block(s, clean)[10] == -source(10));
    CHECK(show(s, 8, false));
    s.tracks()[0]->set_filters(0);
    const std::vector<float> got = one_block(s, clean);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(got[i] == source(i));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_before_the_filters();
    failed += test_a_freeze_passes_them_by();
    failed += test_another_track_on_the_row_starts_at_its_own();
    if (failed != 0) return 1;
    std::printf("test_track_input_stage: ok\n");
    return 0;
}
