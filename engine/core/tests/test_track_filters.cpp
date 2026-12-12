// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0371: the strip filters sit after a track's source and before its
// inserts. What reaches the insert chain is the source untouched while
// both are out, and exactly the filter bank's output when one is in, at
// the track's own width (a widened mono track is filtered while mono);
// the same session cut into other block sizes gives the same bits (live
// and offline agree); a switch or a sweep mid-play does not click; and
// none of it touches the heap on the audio thread.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "graph_schedule_fake.h"
#include "playback_test.h"
#include "sonora/dsp/track_filter_bank.h"
#include "sonora/insert_chain_runner.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

namespace sonora {
// filter_source() is private; a stereo source needs disk playback to reach
// it through process(), so the stereo case calls it directly.
struct SessionTestAccess {
    static void filter(Session& s, uint32_t e, bool stereo, float* const out[2], uint32_t n) {
        s.filter_source(*s.plans().current(), e, stereo, out, n);
    }
};
}  // namespace sonora

namespace {

using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;
using sonora::ChainBinding;
using sonora::PlaybackPlan;
using sonora::PlanNode;
using sonora::Session;
using sonora::dsp::TrackFilterBank;
using sonora::dsp::TrackFilterParams;

constexpr uint32_t kTotal = 8192;
constexpr double kRate = 48000.0;

// Records what enters the chain, both planes, into storage sized up front,
// and passes it through.
class CaptureRunner final : public sonora::InsertChainRunner {
public:
    CaptureRunner() : left(kTotal, 0.0f), right(kTotal, 0.0f) {}
    void begin(uint64_t) noexcept SONORA_RT override {}
    void end() noexcept SONORA_RT override {}
    uint32_t block_frames() const noexcept SONORA_RT override { return 0; }
    void skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) out[0][i] = out[1][i] = 0.0f;
    }
    void run(const PlanNode&, const float* const in[2], float* const out[2], uint32_t frames,
             const sonora::ChainParamEvent*, uint32_t) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames && at + i < kTotal; ++i) {
            left[at + i] = in[0][i];
            right[at + i] = in[1][i];
        }
        at += frames;
        for (uint32_t i = 0; i < frames; ++i) {
            out[0][i] = in[0][i];
            out[1][i] = in[1][i];
        }
    }
    void tail(const PlanNode& node, const float* const in[2], float* const out[2],
              uint32_t frames) noexcept SONORA_RT override {
        run(node, in, out, frames, nullptr, 0);
    }
    std::vector<float> left, right;
    uint32_t at = 0;
};

sonora::SessionConfig config(sonora::GraphScheduler* scheduler) {
    sonora::SessionConfig cfg;
    cfg.dir = "test_track_filters_unused";
    cfg.track_count = 1;
    cfg.sample_rate = static_cast<uint32_t>(kRate);
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_buses = 2;
    cfg.graph_scheduler = scheduler;
    return cfg;
}

// One mono track with a chain into the Master; `out` 2 widens it (ADR-0367).
PlaybackPlan* plan(Session& s, sonora::DelayLinePool& pool, uint16_t out, uint64_t plan_filters = 0,
                   bool with_mix = false) {
    ChainBinding c;
    c.active = true;
    c.chain_id = 900;
    c.channel_slot = 0;
    c.param_store = 0;
    c.node_state = 0;
    c.out_channels = out;
    std::vector<ChainBinding> chains{c};
    sonora::MixLayout mix;
    const sonora::GraphSize g = sonora::mix_graph_size(1, chains.data(), mix);
    sonora::PlanSizes sizes;
    sizes.tracks = 1;
    sizes.nodes = g.nodes;
    sizes.edges = g.edges;
    if (with_mix) sizes.track_mix = 1;
    PlaybackPlan* p = sonora::create_plan(sizes);
    if (with_mix) {
        // A plan that moved another track onto row 0: its mix rides the plan
        // until the atomics catch up (mix_serial), filters included.
        p->mix_serial = 7;
        sonora::PlanTrackMix& m = p->track_mix[0];
        m.monitor = static_cast<uint8_t>(sonora::Track::Monitor::Input);
        m.input = 0;
        m.track = 42;
        m.filters = plan_filters;
    }
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->tracks[0].engine_track = 0;
    p->tracks[0].channels = 1;
    sonora::layout_mix_graph(*p, chains.data(), mix);
    if (out > 1) p->tracks[0].out_channels = out;
    sonora::compensate(*p, s.max_delay_frames(), pool);
    return p;
}

float source(uint32_t i) {
    const double t = static_cast<double>(i) / kRate;
    return static_cast<float>(0.4 * std::sin(2.0 * 3.141592653589793 * 100.0 * t) +
                              0.2 * std::sin(2.0 * 3.141592653589793 * 700.0 * t));
}

TrackFilterParams engaged() {
    TrackFilterParams p;
    p.hp_on = true;
    p.hp_hz = 200.0f;
    p.hp_steep = true;
    p.lp_on = true;
    p.lp_hz = 2000.0f;
    return p;
}

// What the strip asks for at frame `at`: `params(at)`, changed only on a
// 1024-frame line so every block size here meets each change at its frame.
using Script = TrackFilterParams (*)(uint32_t at);

struct Run {
    std::vector<float> left, right;
    bool heap_clean = false;
    uint64_t invalid = 0;
};

Run play(uint32_t block, uint16_t widen, Script script, bool plan_mix = false) {
    graph_test::FakeGraphScheduler sched(4096, 0);
    Session s(config(&sched));
    for (auto& t : s.tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    CaptureRunner runner;
    s.set_insert_chains(&runner);
    sonora::DelayLinePool pool(s.delay_lines());
    Run r;
    const uint64_t word = sonora::dsp::pack_track_filters(engaged());
    if (!playback_test::publish_plan(s, plan(s, pool, widen, word, plan_mix))) return r;
    std::vector<float> in(block), l(block), rr(block);
    const float* inputs[1] = {in.data()};
    float* outputs[2] = {l.data(), rr.data()};
    sonora::backend::AudioBlock b{};
    b.inputs = inputs;
    b.input_count = 1;
    b.outputs = outputs;
    b.output_count = 2;
    uint64_t ns = 1'000'000'000;
    bool clean = true;
    for (uint32_t at = 0; at < kTotal;) {
        const uint32_t line = (at / 1024 + 1) * 1024;
        const uint32_t n = std::min({block, kTotal - at, line - at});
        for (uint32_t i = 0; i < n; ++i) in[i] = source(at + i);
        if (!plan_mix) s.tracks()[0]->set_filters(sonora::dsp::pack_track_filters(script(at)));
        b.nframes = n;
        b.callback_ns = ns;
        ns += 1'000'000;
        sonora::backend::ProcessCallback& cb = s;
        reset_heap_counts();
        t_counting = true;
        cb.process(b);
        t_counting = false;
        clean = clean && heap_untouched();
        at += n;
    }
    r.left = runner.left;
    r.right = runner.right;
    r.heap_clean = clean;
    r.invalid = s.invalid_plan_blocks();
    return r;
}

TrackFilterParams always_out(uint32_t) { return TrackFilterParams{}; }
TrackFilterParams always_in(uint32_t) { return engaged(); }
// In and out, swept end to end and back: every move the strip makes.
TrackFilterParams busy(uint32_t at) {
    TrackFilterParams p = engaged();
    const uint32_t step = at / 1024;
    p.hp_on = step % 3 != 2;
    p.hp_hz = step % 2 == 0 ? 2000.0f : 20.0f;
    p.lp_on = step >= 2 && step != 5;
    p.lp_hz = step % 2 == 0 ? 1000.0f : 20000.0f;
    p.lp_steep = step >= 4;
    return p;
}

int test_out_is_bit_exact() {
    const Run r = play(64, 0, always_out);
    CHECK(r.heap_clean && r.invalid == 0);
    for (uint32_t i = 0; i < kTotal; ++i) {
        CHECK(r.left[i] == source(i));
    }
    return 0;
}

// Exactly the bank's output, one plane, the copy on side 1 filtered too
// (the mono plane is filtered before it is copied for the chain).
int test_in_is_the_bank_before_the_inserts() {
    for (const uint16_t widen : {uint16_t{0}, uint16_t{2}}) {
        const Run r = play(64, widen, always_in);
        CHECK(r.heap_clean && r.invalid == 0);
        TrackFilterBank bank(kRate);
        bank.set_target(engaged());
        bank.snap();
        std::vector<float> ref(kTotal);
        for (uint32_t i = 0; i < kTotal; ++i) ref[i] = source(i);
        float* planes[1] = {ref.data()};
        bank.process(planes, 1, kTotal);
        CHECK(std::memcmp(ref.data(), r.left.data(), kTotal * sizeof(float)) == 0);
        CHECK(std::memcmp(ref.data(), r.right.data(), kTotal * sizeof(float)) == 0);
    }
    return 0;
}

// Live blocks of 64, an offline render's 256, and odd ones: the same bits,
// so the null is exact (far below -120 dBFS).
int test_block_size_does_not_change_the_render() {
    const Run a = play(64, 0, busy);
    const Run b = play(256, 0, busy);
    const Run c = play(100, 0, busy);
    CHECK(a.heap_clean && b.heap_clean && c.heap_clean);
    double worst = 0.0;
    for (uint32_t i = 0; i < kTotal; ++i) {
        worst = std::fmax(worst, std::fabs(double(a.left[i]) - b.left[i]));
        worst = std::fmax(worst, std::fabs(double(a.left[i]) - c.left[i]));
    }
    std::printf("live vs offline: worst difference %.3g\n", worst);
    CHECK(worst <= std::pow(10.0, -120.0 / 20.0));
    return 0;
}

// The 100 Hz part moves at most 0.0052 a sample and the 700 Hz part 0.0183;
// a switch or a jump unsmoothed steps by up to the whole 0.6.
int test_moves_do_not_click() {
    const Run r = play(64, 0, busy);
    double worst = 0.0;
    for (uint32_t i = 1; i < kTotal; ++i) {
        worst = std::fmax(worst, std::fabs(double(r.left[i]) - r.left[i - 1]));
    }
    std::printf("largest step while switching and sweeping: %.4f\n", worst);
    CHECK(worst < 0.05);
    return 0;
}

// ADR-0023 §4: while the atomics hold the row's previous track (here: its
// filters out), the plan's filters play, from the first block.
int test_moved_track_plays_its_own_filters_first() {
    const Run r = play(64, 0, always_out, true);
    CHECK(r.heap_clean && r.invalid == 0);
    TrackFilterBank bank(kRate);
    bank.set_target(engaged());
    bank.snap();
    std::vector<float> ref(kTotal);
    for (uint32_t i = 0; i < kTotal; ++i) ref[i] = source(i);
    float* planes[1] = {ref.data()};
    bank.process(planes, 1, kTotal);
    CHECK(std::memcmp(ref.data(), r.left.data(), 64 * sizeof(float)) == 0);
    CHECK(std::memcmp(ref.data(), r.left.data(), kTotal * sizeof(float)) == 0);
    return 0;
}

// A stereo source: both sides filtered, each its own state.
int test_stereo_source_filters_both_sides() {
    graph_test::FakeGraphScheduler sched(4096, 0);
    Session s(config(&sched));
    sonora::DelayLinePool pool(s.delay_lines());
    CHECK(playback_test::publish_plan(s, plan(s, pool, 0)));
    s.tracks()[0]->set_filters(sonora::dsp::pack_track_filters(engaged()));
    std::vector<float> l(256), r(256), refl(256), refr(256);
    for (uint32_t i = 0; i < 256; ++i) {
        l[i] = refl[i] = source(i);
        r[i] = refr[i] = -0.5f * source(i + 37);
    }
    float* const out[2] = {l.data(), r.data()};
    reset_heap_counts();
    t_counting = true;
    sonora::SessionTestAccess::filter(s, 0, true, out, 256);
    t_counting = false;
    CHECK(heap_untouched());
    TrackFilterBank bank(kRate);
    bank.set_target(engaged());
    bank.snap();
    float* planes[2] = {refl.data(), refr.data()};
    bank.process(planes, 2, 256);
    CHECK(std::memcmp(l.data(), refl.data(), sizeof(float) * 256) == 0);
    CHECK(std::memcmp(r.data(), refr.data(), sizeof(float) * 256) == 0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_out_is_bit_exact();
    failed += test_in_is_the_bank_before_the_inserts();
    failed += test_block_size_does_not_change_the_render();
    failed += test_moves_do_not_click();
    failed += test_stereo_source_filters_both_sides();
    failed += test_moved_track_plays_its_own_filters_first();
    if (failed != 0) {
        std::fprintf(stderr, "test_track_filters: %d failed\n", failed);
        return 1;
    }
    std::printf("test_track_filters: ok\n");
    return 0;
}
