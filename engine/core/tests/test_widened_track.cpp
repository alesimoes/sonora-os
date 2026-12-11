// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0367: a mono track whose chain an insert widened plays both sides of
// the chain's output, through the balance law of a stereo strip, with no
// allocation; a plan whose chain claims another width is refused.
#include <cmath>
#include <cstdio>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "graph_schedule_fake.h"
#include "playback_test.h"
#include "sonora/insert_chain_runner.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

namespace {

using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;
using sonora::ChainBinding;
using sonora::NodeKind;
using sonora::PlaybackPlan;
using sonora::PlanNode;
using sonora::Session;

constexpr uint32_t kFrames = 64;

// A widening insert: L is the input, R its inverse. A chain that is not
// widened passes its one plane through, as a mono chain does.
class SpreadRunner final : public sonora::InsertChainRunner {
public:
    void begin(uint64_t) noexcept SONORA_RT override {}
    void end() noexcept SONORA_RT override {}
    uint32_t block_frames() const noexcept SONORA_RT override { return 0; }
    void skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) out[0][i] = out[1][i] = 0.0f;
    }
    void run(const PlanNode& node, const float* const in[2], float* const out[2], uint32_t frames,
             const sonora::ChainParamEvent*, uint32_t) noexcept SONORA_RT override {
        const bool wide = sonora::node_out_channels(node) == 2;
        for (uint32_t i = 0; i < frames; ++i) {
            const float x = in[0][i];
            out[0][i] = x;
            out[1][i] = wide ? -x : x;
        }
    }
    // The host of a removed chain played out: the same spread when the
    // chain it ran was widened.
    void tail(const PlanNode& node, const float* const in[2], float* const out[2],
              uint32_t frames) noexcept SONORA_RT override {
        ++tails;
        run(node, in, out, frames, nullptr, 0);
    }
    uint64_t tails = 0;
};

sonora::SessionConfig config(sonora::GraphScheduler* scheduler) {
    sonora::SessionConfig cfg;
    cfg.dir = "test_widened_track_unused";
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_buses = 2;
    cfg.graph_scheduler = scheduler;
    return cfg;
}

// One mono track with a chain into the Master; `out` is what the chain
// leaves (0: its own width), as plan_builder_width.cpp sets it.
// `tail`: the chain's last insert was removed and its host plays out.
PlaybackPlan* plan(Session& s, sonora::DelayLinePool& pool, uint16_t out, bool tail = false) {
    ChainBinding c;
    c.active = true;
    c.chain_id = 900;
    c.channel_slot = 0;
    c.param_store = 0;
    c.node_state = 0;
    if (tail) {
        c.channel_slot = sonora::kNoChannelSlot;
        c.prev_channel_slot = 0;
    }
    c.out_channels = out;
    std::vector<ChainBinding> chains{c};
    sonora::MixLayout mix;
    const sonora::GraphSize g = sonora::mix_graph_size(1, chains.data(), mix);
    sonora::PlanSizes sizes;
    sizes.tracks = 1;
    sizes.nodes = g.nodes;
    sizes.edges = g.edges;
    PlaybackPlan* p = sonora::create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->tracks[0].engine_track = 0;
    p->tracks[0].channels = 1;
    sonora::layout_mix_graph(*p, chains.data(), mix);
    if (out > 1) p->tracks[0].out_channels = out;
    sonora::compensate(*p, s.max_delay_frames(), pool);
    return p;
}

struct Deck {
    std::vector<float> in[2];
    const float* inputs[2];
    std::vector<float> out[2];
    float* outputs[2];
    sonora::backend::AudioBlock block{};
    uint64_t at = 1'000'000'000;
    Deck() {
        for (int c = 0; c < 2; ++c) {
            in[c].assign(kFrames, 0.25f);
            out[c].assign(kFrames, 0.0f);
            inputs[c] = in[c].data();
            outputs[c] = out[c].data();
        }
        block.inputs = inputs;
        block.input_count = 2;
        block.outputs = outputs;
        block.output_count = 2;
        block.nframes = kFrames;
    }
    void play(Session& s) {
        block.callback_ns = at;
        at += 1'000'000;
        sonora::backend::ProcessCallback& cb = s;
        t_counting = true;
        cb.process(block);
        t_counting = false;
    }
    float left() const { return out[0][kFrames - 1]; }
    float right() const { return out[1][kFrames - 1]; }
};

struct Played {
    float l = 0, r = 0;
};

int play_with(uint16_t out_channels, Played& played, bool tail = false, uint64_t* tails = nullptr) {
    graph_test::FakeGraphScheduler sched(4096, 0);
    Session s(config(&sched));
    for (auto& t : s.tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    SpreadRunner runner;
    s.set_insert_chains(&runner);
    sonora::DelayLinePool pool(s.delay_lines());
    CHECK(playback_test::publish_plan(s, plan(s, pool, out_channels, tail)));
    Deck deck;
    reset_heap_counts();
    for (int i = 0; i < 4; ++i) deck.play(s);
    CHECK(heap_untouched());
    CHECK(s.invalid_plan_blocks() == 0);
    played = Played{deck.left(), deck.right()};
    if (tails != nullptr) *tails = runner.tails;
    return 0;
}

int test_widened_track_plays_both_sides() {
    Played mono, wide;
    CHECK(play_with(0, mono) == 0);
    CHECK(play_with(2, wide) == 0);
    std::printf("mono %.6f/%.6f wide %.6f/%.6f\n", mono.l, mono.r, wide.l, wide.r);
    // Unwidened: one plane panned to the centre by the pan law.
    CHECK(mono.l > 0.0f && std::fabs(mono.l - mono.r) < 1e-6f);
    // Widened: the chain's two sides reach the outputs as they left it,
    // through the balance law, trimmed to the mono pan law's centre level:
    // a level-neutral widening insert does not change the track's level.
    CHECK(wide.l > 0.0f && std::fabs(wide.l + wide.r) < 1e-6f);
    CHECK(std::fabs(wide.l - mono.l) < 1e-6f);
    std::printf("centre: mono path %.6f per side, widened %.6f (%.2f dB)\n", mono.l, wide.l,
                20.0 * std::log10(double(wide.l) / double(mono.l)));
    return 0;
}

// The widening insert removed mid-play: its host's tail still plays both
// sides, and the strip stays stereo for that plan.
int test_removed_widening_insert_keeps_a_stereo_tail() {
    Played tail;
    uint64_t tails = 0;
    CHECK(play_with(2, tail, true, &tails) == 0);
    CHECK(tails > 0);
    CHECK(tail.l > 0.0f && std::fabs(tail.l + tail.r) < 1e-6f);
    return 0;
}

int test_wrong_widths_are_refused() {
    graph_test::FakeGraphScheduler sched(4096, 0);
    Session s(config(&sched));
    sonora::DelayLinePool pool(s.delay_lines());
    PlaybackPlan* p = plan(s, pool, 2);
    for (uint32_t i = 0; i < p->node_count; ++i)
        if (p->nodes[i].kind == NodeKind::InsertChain) p->nodes[i].out_channels = 3;
    CHECK(playback_test::publish_plan(s, p));
    Deck deck;
    const uint64_t before = s.invalid_plan_blocks();
    deck.play(s);
    CHECK(s.invalid_plan_blocks() == before + 1);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_widened_track_plays_both_sides();
    failed += test_removed_widening_insert_keeps_a_stereo_tail();
    failed += test_wrong_widths_are_refused();
    if (failed != 0) {
        std::fprintf(stderr, "test_widened_track: %d failed\n", failed);
        return 1;
    }
    std::printf("test_widened_track: ok\n");
    return 0;
}
