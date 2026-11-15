// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chain runner's end() runs once in every callback whose begin() ran
// (ADR-0012 §7.2 step 3, the hosts' tick), however the mix went. It used to
// run inside the plan's last InsertChain node, so a callback that dropped
// that node at a late worker's fence never called it: no tick to the hosts,
// and the client left inside its callback. Since ADR-0244 the Master's chain
// is that last node in every plan with one. Also: a plan that names one bus
// twice, or the Master's chain twice, is refused.
#include <cstdio>
#include <memory>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "graph_schedule_fake.h"
#include "playback_test.h"
#include "sonora/insert_chain_runner.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

namespace sonora {
// The fence's book is private to Session; only a test writes it.
struct SessionTestAccess {
    // As if a worker claimed node `late` and is still out, writing the
    // scratch buffer `buffer`: the next pass drops every node on it.
    static void hold_late_worker(Session& s, uint32_t late, uint32_t buffer) {
        s.graph_arm_[late].store(2, std::memory_order_relaxed);   // claimed
        s.graph_flight_[s.graph_flights_++] = Session::GraphFlight{late, buffer, ~uint32_t{0}};
    }
    static void release_late_worker(Session& s, uint32_t late) {
        s.graph_arm_[late].store(0, std::memory_order_release);   // idle
    }
};
}  // namespace sonora

namespace {

using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;
using sonora::ChainBinding;
using sonora::NodeKind;
using sonora::PlaybackPlan;
using sonora::PlanNode;
using sonora::Session;
using sonora::SessionTestAccess;

constexpr uint32_t kFrames = 64;

class CountingRunner final : public sonora::InsertChainRunner {
public:
    void begin(uint64_t) noexcept SONORA_RT override { ++begins; }
    void end() noexcept SONORA_RT override { ++ends; }
    uint32_t block_frames() const noexcept SONORA_RT override { return 0; }
    void skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) out[0][i] = out[1][i] = 0.0f;
    }
    void run(const PlanNode&, const float* const in[2], float* const out[2], uint32_t frames,
             const sonora::ChainParamEvent*, uint32_t) noexcept SONORA_RT override {
        ++runs;
        for (uint32_t i = 0; i < frames; ++i) {
            out[0][i] = in[0][i];
            out[1][i] = in[1][i];
        }
    }
    uint64_t begins = 0;
    uint64_t ends = 0;
    uint64_t runs = 0;
};

sonora::SessionConfig config(sonora::GraphScheduler* scheduler) {
    sonora::SessionConfig cfg;
    cfg.dir = "test_chain_end_unused";
    cfg.track_count = 2;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_buses = 2;
    cfg.graph_scheduler = scheduler;
    return cfg;
}

ChainBinding bound(uint32_t slot) {
    ChainBinding c;
    c.active = true;
    c.chain_id = 900 + slot;
    c.channel_slot = slot;
    c.param_store = slot;
    c.node_state = slot;
    return c;
}

// Two tracks with chains into the Master, whose own chain is the plan's
// last insert node.
PlaybackPlan* master_plan(Session& s, sonora::DelayLinePool& pool) {
    std::vector<ChainBinding> chains{bound(0), bound(1)};
    ChainBinding master = bound(2);
    sonora::MixLayout mix;
    mix.master_chain = &master;
    const sonora::GraphSize g = sonora::mix_graph_size(2, chains.data(), mix);
    sonora::PlanSizes sizes;
    sizes.tracks = 2;
    sizes.nodes = g.nodes;
    sizes.edges = g.edges;
    PlaybackPlan* p = sonora::create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    for (uint32_t t = 0; t < 2; ++t) {
        p->tracks[t].engine_track = t;
        p->tracks[t].channels = 1;
    }
    sonora::layout_mix_graph(*p, chains.data(), mix);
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
};

int test_end_runs_when_the_last_chain_is_fenced() {
    graph_test::FakeGraphScheduler sched(4096, 2);
    Session s(config(&sched));
    for (auto& t : s.tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    CountingRunner runner;
    s.set_insert_chains(&runner);
    sonora::DelayLinePool pool(s.delay_lines());
    PlaybackPlan* p = master_plan(s, pool);
    const uint32_t last = p->last_insert_node;
    CHECK(last < p->node_count && p->nodes[last].kind == NodeKind::InsertChain);
    CHECK(p->nodes[last].strip == sonora::ChainStrip::Master);
    const uint32_t buffer = p->nodes[last].scratch_buffer;
    // A node no worker would ever take, as the late one: track 0's source.
    uint32_t late = p->node_count;
    for (uint32_t i = 0; i < p->node_count; ++i) {
        if (p->nodes[i].kind == NodeKind::TrackSource) late = i;
    }
    CHECK(late < p->node_count);
    CHECK(playback_test::publish_plan(s, p));
    Deck deck;
    reset_heap_counts();
    deck.play(s);
    CHECK(runner.begins == 1 && runner.ends == 1);

    SessionTestAccess::hold_late_worker(s, late, buffer);
    const uint64_t fenced = s.graph_fenced();
    deck.play(s);
    // The Master's chain was dropped at the fence, and the callback still
    // told the hosts it was over.
    CHECK(s.graph_fenced() > fenced);
    CHECK(runner.begins == 2);
    CHECK(runner.ends == 2);
    SessionTestAccess::release_late_worker(s, late);
    deck.play(s);
    CHECK(runner.begins == 3 && runner.ends == 3);
    CHECK(heap_untouched());
    return 0;
}

// One AuxFader and one return chain per bus, one Master chain: a plan that
// names either twice would have two writers on one meter or one host
// channel, and is refused.
int test_duplicate_strips_are_refused() {
    graph_test::FakeGraphScheduler sched(4096, 0);
    Session s(config(&sched));
    sonora::DelayLinePool pool(s.delay_lines());
    PlaybackPlan* p = master_plan(s, pool);
    // Every track chain becomes a second Master chain.
    for (uint32_t i = 0; i < p->node_count; ++i) {
        if (p->nodes[i].kind == NodeKind::InsertChain) p->nodes[i].strip = sonora::ChainStrip::Master;
    }
    CHECK(playback_test::publish_plan(s, p));
    Deck deck;
    uint64_t before = s.invalid_plan_blocks();
    deck.play(s);
    CHECK(s.invalid_plan_blocks() == before + 1);

    // Two AuxFaders of one bus.
    std::vector<ChainBinding> none(2);
    std::vector<uint32_t> order{0, 1};
    sonora::MixLayout mix;
    mix.bus_count = 2;
    mix.bus_order = order.data();
    const sonora::GraphSize g = sonora::mix_graph_size(2, none.data(), mix);
    sonora::PlanSizes sizes;
    sizes.tracks = 2;
    sizes.nodes = g.nodes;
    sizes.edges = g.edges;
    PlaybackPlan* q = sonora::create_plan(sizes);
    q->epoch = s.plans().next_epoch();
    q->chunk_frames = 256;
    for (uint32_t t = 0; t < 2; ++t) {
        q->tracks[t].engine_track = t;
        q->tracks[t].channels = 1;
    }
    sonora::layout_mix_graph(*q, none.data(), mix);
    for (uint32_t i = 0; i < q->node_count; ++i) {
        if (q->nodes[i].kind == NodeKind::AuxFader || q->nodes[i].kind == NodeKind::AuxSum) {
            q->nodes[i].track = 0;
        }
    }
    CHECK(playback_test::publish_plan(s, q));
    before = s.invalid_plan_blocks();
    deck.play(s);
    CHECK(s.invalid_plan_blocks() == before + 1);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_end_runs_when_the_last_chain_is_fenced();
    failed += test_duplicate_strips_are_refused();
    if (failed != 0) {
        std::fprintf(stderr, "test_chain_end: %d failed\n", failed);
        return 1;
    }
    std::printf("test_chain_end: ok\n");
    return 0;
}
