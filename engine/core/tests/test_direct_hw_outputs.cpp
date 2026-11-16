// SPDX-License-Identifier: GPL-3.0-or-later
//
// Direct hardware outputs through Session::process() (ADR-0265): an output
// path on any channel, mono or stereo, odd or even; paths and the Master
// adding on a shared channel; channels past the device written nowhere; and
// a route changed by plan swap while processing, with no heap touched on the
// audio thread.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

namespace {

using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;
using sonora::DelayLinePool;
using sonora::MixLayout;
using sonora::NodeKind;
using sonora::PlaybackPlan;
using sonora::PlanNode;
using sonora::Session;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kNoBus = sonora::kNoBus;
constexpr uint16_t kNoHw = sonora::kNoHardware;
constexpr uint32_t kNoMain[2] = {sonora::kNoMainOut, sonora::kNoMainOut};
constexpr uint32_t kMain12[2] = {0, 1};

// Exact in float, distinct per frame.
float signal(int64_t t) { return 1.0f + static_cast<float>(t % 4096) / 4096.0f; }

// One path per engine bus: its first channel and width.
struct Path {
    uint16_t first = kNoHw;
    uint8_t width = 2;
};

struct Rig {
    std::unique_ptr<Session> session;
    std::vector<std::vector<float>> in;
    std::vector<const float*> in_ptrs;
    static constexpr uint32_t kMaxOutputs = 20;
    std::vector<float> out[kMaxOutputs];
    float* out_ptrs[kMaxOutputs];
    uint32_t outputs;
    int64_t frame = 0;

    Rig(int tracks, uint32_t output_count) : outputs(output_count) {
        sonora::SessionConfig cfg;
        cfg.dir = "test_direct_hw_unused";
        cfg.track_count = tracks;
        cfg.ring_seconds = 0.1;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 64;
        cfg.playback.max_block_frames = 256;
        cfg.playback.max_delay_frames = 4096;
        cfg.playback.max_buses = 4;
        cfg.playback.max_delayed_edges = 128;
        session = std::make_unique<Session>(cfg);
        in.assign(tracks, std::vector<float>(kBlock, 0.0f));
        for (auto& v : in) in_ptrs.push_back(v.data());
        for (uint32_t o = 0; o < kMaxOutputs; ++o) {
            out[o].assign(kBlock, 0.0f);
            out_ptrs[o] = out[o].data();
        }
        for (auto& t : session->tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    }

    // Tracks routed by `track_out` (engine bus or kNoBus), one bus per path
    // in `paths`, each at unity; laid out and compensated as the builder does.
    PlaybackPlan* plan(std::vector<uint32_t> track_out, const std::vector<Path>& paths,
                       DelayLinePool& pool, float pan_exponent = 0.0f,
                       const uint32_t (&main)[2] = kNoMain) {
        const auto tracks = static_cast<uint32_t>(session->tracks().size());
        const auto buses = static_cast<uint32_t>(paths.size());
        track_out.resize(tracks, kNoBus);
        std::vector<uint32_t> bus_out(buses, kNoBus);
        std::vector<uint32_t> order(buses);
        std::vector<uint16_t> hw(buses);
        std::vector<uint8_t> width(buses);
        for (uint32_t b = 0; b < buses; ++b) {
            order[b] = b;
            hw[b] = paths[b].first;
            width[b] = paths[b].width;
        }
        std::vector<sonora::ChainBinding> chains(tracks);
        MixLayout mix;
        mix.track_outputs = track_out.data();
        mix.bus_outputs = bus_out.data();
        mix.bus_hardware = hw.data();
        mix.bus_hardware_width = width.data();
        mix.bus_count = buses;
        mix.bus_order = order.data();
        mix.main_out[0] = main[0];
        mix.main_out[1] = main[1];
        const sonora::GraphSize g = sonora::mix_graph_size(tracks, chains.data(), mix);
        sonora::PlanSizes sizes;
        sizes.tracks = tracks;
        sizes.nodes = g.nodes;
        sizes.edges = g.edges;
        PlaybackPlan* p = sonora::create_plan(sizes);
        p->epoch = session->plans().next_epoch();
        p->chunk_frames = 256;
        p->pan_exponent = pan_exponent;
        if (main[0] != sonora::kNoMainOut) {
            p->monitor_out[0] = main[0];
            p->monitor_out[1] = main[1];
        }
        for (uint32_t t = 0; t < tracks; ++t) {
            p->tracks[t].engine_track = t;
            p->tracks[t].channels = 1;
        }
        sonora::layout_mix_graph(*p, chains.data(), mix);
        sonora::compensate(*p, session->max_delay_frames(), pool);
        return p;
    }

    bool publish(PlaybackPlan* p) { return playback_test::publish_plan(*session, p); }

    void block() {
        for (auto& v : in) {
            for (uint32_t i = 0; i < kBlock; ++i) v[i] = signal(frame + i);
        }
        // Stale data from the device's last cycle: the session must clear it.
        for (uint32_t o = 0; o < kMaxOutputs; ++o) {
            for (uint32_t i = 0; i < kBlock; ++i) out[o][i] = 99.0f;
        }
        sonora::backend::AudioBlock b{};
        b.inputs = in_ptrs.data();
        b.input_count = static_cast<uint32_t>(in_ptrs.size());
        b.outputs = out_ptrs;
        b.output_count = outputs;
        b.nframes = kBlock;
        b.callback_ns = 1'000'000'000 + static_cast<uint64_t>(frame) * 1000;
        t_counting = true;
        session->process(b);
        t_counting = false;
        frame += kBlock;
    }

    // Plays past every ramp, then one block to check; its first frame.
    int64_t settle() {
        for (uint32_t f = 0; f < session->edge_ramp_frames() + 2 * kBlock; f += kBlock) block();
        const int64_t at = frame;
        block();
        return at;
    }
};

// Every channel `c` of the last block holds want(c, x) per frame.
template <typename F>
bool outputs_are(const Rig& rig, int64_t at, F want) {
    for (uint32_t c = 0; c < rig.outputs; ++c) {
        for (uint32_t i = 0; i < kBlock; ++i) {
            const float x = signal(at + i);
            const float w = want(c, x);
            if (std::fabs(rig.out[c][i] - w) > 1e-5f * std::fabs(w) + 1e-7f) {
                std::fprintf(stderr, "  out %u frame %u: %g want %g\n", c, i, rig.out[c][i], w);
                return false;
            }
        }
    }
    return true;
}

// Untouched by the session: the stale value the rig wrote.
bool untouched(const Rig& rig, uint32_t c) {
    for (uint32_t i = 0; i < kBlock; ++i) {
        if (rig.out[c][i] != 99.0f) return false;
    }
    return true;
}

// A mono track to mono Out 8 plays on index 7 only; with the -3 dB pan law
// a centred mono source folds back to unity.
int test_mono_path_plays_on_one_channel() {
    Rig rig(1, 12);
    DelayLinePool pool(rig.session->delay_lines());
    PlaybackPlan* p = rig.plan({0}, {{7, 1}}, pool, 0.5f);
    const PlanNode& sink = p->nodes[p->node_count - 1];
    CHECK(sink.kind == NodeKind::PathOut && sink.hardware_out == 7 && sink.hardware_width == 1);
    CHECK(rig.publish(p));
    reset_heap_counts();
    const int64_t at = rig.settle();
    CHECK(outputs_are(rig, at, [](uint32_t c, float x) { return c == 7 ? x : 0.0f; }));
    CHECK(heap_untouched());
    return 0;
}

// Stereo to Out 15-16, and to the odd pair Out 2-3.
int test_stereo_paths_on_any_pair() {
    for (const uint16_t first : {uint16_t{14}, uint16_t{1}}) {
        Rig rig(1, 20);
        DelayLinePool pool(rig.session->delay_lines());
        CHECK(rig.publish(rig.plan({0}, {{first, 2}}, pool)));
        const int64_t at = rig.settle();
        CHECK(outputs_are(rig, at, [first](uint32_t c, float x) {
            return c == first || c == first + 1u ? x : 0.0f;
        }));
    }
    return 0;
}

// Two tracks through two paths on one channel add; a mono Out 1 and a
// stereo Out 1-2 add; a path on the Master's pair adds to the Master.
int test_paths_on_one_channel_add() {
    {
        Rig rig(2, 12);
        rig.session->tracks()[1]->set_gain(0.5f);
        DelayLinePool pool(rig.session->delay_lines());
        CHECK(rig.publish(rig.plan({0, 1}, {{9, 1}, {9, 1}}, pool)));
        const int64_t at = rig.settle();
        CHECK(outputs_are(rig, at, [](uint32_t c, float x) {
            return c == 9 ? (x + x) * 0.70710678f + (0.5f * x + 0.5f * x) * 0.70710678f : 0.0f;
        }));
    }
    {
        Rig rig(2, 12);
        rig.session->tracks()[1]->set_gain(0.5f);
        DelayLinePool pool(rig.session->delay_lines());
        CHECK(rig.publish(rig.plan({0, 1}, {{0, 1}, {0, 2}}, pool)));
        const int64_t at = rig.settle();
        CHECK(outputs_are(rig, at, [](uint32_t c, float x) {
            if (c == 0) return (x + x) * 0.70710678f + 0.5f * x;
            return c == 1 ? 0.5f * x : 0.0f;
        }));
    }
    {
        // Two stereo paths on one pair, Out 5-6.
        Rig rig(2, 12);
        rig.session->tracks()[1]->set_gain(0.5f);
        DelayLinePool pool(rig.session->delay_lines());
        CHECK(rig.publish(rig.plan({0, 1}, {{4, 2}, {4, 2}}, pool)));
        const int64_t at = rig.settle();
        CHECK(outputs_are(rig, at, [](uint32_t c, float x) {
            return c == 4 || c == 5 ? x + 0.5f * x : 0.0f;
        }));
    }
    {
        // Track 0 on the Master (1-2), track 1 through a path on 1-2 too.
        Rig rig(2, 12);
        rig.session->tracks()[1]->set_gain(0.25f);
        DelayLinePool pool(rig.session->delay_lines());
        CHECK(rig.publish(rig.plan({kNoBus, 0}, {{0, 2}}, pool)));
        const int64_t at = rig.settle();
        CHECK(outputs_are(rig, at, [](uint32_t c, float x) { return c < 2 ? x + 0.25f * x : 0.0f; }));
    }
    return 0;
}

// Channels past output_count are written nowhere: a path past the device,
// and a stereo path straddling its end plays the left only.
int test_channels_past_the_device_are_skipped() {
    Rig rig(2, 12);
    rig.session->tracks()[0]->set_pan(-1.0f);
    rig.session->tracks()[1]->set_pan(1.0f);
    DelayLinePool pool(rig.session->delay_lines());
    CHECK(rig.publish(rig.plan({0, 1}, {{11, 2}, {12, 1}}, pool, 0.5f)));
    const int64_t at = rig.settle();
    CHECK(outputs_are(rig, at, [](uint32_t c, float x) { return c == 11 ? x : 0.0f; }));
    for (uint32_t c = 12; c < Rig::kMaxOutputs; ++c) CHECK(untouched(rig, c));
    return 0;
}

// RT regression: routes changed by plan swap while processing (Master,
// mono, stereo, shared channel, back) touch no heap on the audio thread.
int test_route_changes_by_swap_allocate_nothing() {
    Rig rig(2, 12);
    DelayLinePool pool(rig.session->delay_lines());
    const std::vector<std::vector<Path>> routes{
        {{7, 1}, {kNoHw, 2}}, {{2, 2}, {7, 1}}, {{7, 1}, {7, 1}}, {{0, 2}, {kNoHw, 2}}};
    std::vector<PlaybackPlan*> plans;
    plans.reserve(routes.size() + 1);
    plans.push_back(rig.plan({kNoBus, kNoBus}, {}, pool));
    for (const auto& r : routes) plans.push_back(rig.plan({0, 1}, r, pool));
    reset_heap_counts();
    for (PlaybackPlan* p : plans) {
        CHECK(rig.publish(p));
        for (int i = 0; i < 3; ++i) rig.block();
    }
    CHECK(heap_untouched());
    const int64_t at = rig.settle();
    CHECK(outputs_are(rig, at, [](uint32_t c, float x) {
        // The last route: track 0 on a path at 1-2, track 1 on the Master.
        return c < 2 ? x + x : 0.0f;
    }));
    return 0;
}

bool has_path_out(const PlaybackPlan& p) {
    for (uint32_t i = 0; i < p.node_count; ++i) {
        if (p.nodes[i].kind == NodeKind::PathOut) return true;
    }
    return false;
}

// Pro Tools: a track on Out 1 or Out 2 while Main plays Out 1-2 goes through
// Main (its inserts, fader, meter) and lands on that side only. The Master
// at half gain proves it: bypassing Main, Out 1 would play at unity.
int test_mono_sub_path_of_main_goes_through_main() {
    for (const uint16_t side : {uint16_t{0}, uint16_t{1}}) {
        Rig rig(1, 4);
        rig.session->set_bus_gain(0.5f);
        DelayLinePool pool(rig.session->delay_lines());
        PlaybackPlan* p = rig.plan({0}, {{side, 1}}, pool, 0.5f, kMain12);
        CHECK(!has_path_out(*p));
        CHECK(rig.publish(p));
        reset_heap_counts();
        const int64_t at = rig.settle();
        CHECK(outputs_are(rig, at, [side](uint32_t c, float x) { return c == side ? 0.5f * x : 0.0f; }));
        CHECK(heap_untouched());
    }
    return 0;
}

// A stereo path on Main's own pair is Main: the Master's gain applies.
int test_main_pair_path_goes_through_main() {
    Rig rig(1, 4);
    rig.session->set_bus_gain(0.25f);
    DelayLinePool pool(rig.session->delay_lines());
    PlaybackPlan* p = rig.plan({0}, {{0, 2}}, pool, 0.0f, kMain12);
    CHECK(!has_path_out(*p));
    CHECK(rig.publish(p));
    const int64_t at = rig.settle();
    CHECK(outputs_are(rig, at, [](uint32_t c, float x) { return c < 2 ? 0.25f * x : 0.0f; }));
    return 0;
}

// Outputs Main does not cover stay direct: Out 3, and Out 2-3 straddling
// Main's pair, play past the Master's gain.
int test_paths_outside_main_stay_direct() {
    Rig rig(2, 4);
    rig.session->set_bus_gain(0.5f);
    rig.session->tracks()[1]->set_pan(1.0f);
    DelayLinePool pool(rig.session->delay_lines());
    PlaybackPlan* p = rig.plan({0, 1}, {{2, 1}, {1, 2}}, pool, 0.5f, kMain12);
    CHECK(has_path_out(*p));
    CHECK(rig.publish(p));
    const int64_t at = rig.settle();
    CHECK(outputs_are(rig, at, [](uint32_t c, float x) { return c == 2 ? 2.0f * x : 0.0f; }));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_mono_path_plays_on_one_channel);
    t(test_stereo_paths_on_any_pair);
    t(test_paths_on_one_channel_add);
    t(test_channels_past_the_device_are_skipped);
    t(test_route_changes_by_swap_allocate_nothing);
    t(test_mono_sub_path_of_main_goes_through_main);
    t(test_main_pair_path_goes_through_main);
    t(test_paths_outside_main_stay_direct);
    if (failed != 0) {
        std::fprintf(stderr, "direct_hw_outputs: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("direct_hw_outputs: %d passed (heap counter: %s)\n", run, playback_test::heap_counter_scope());
    return 0;
}
