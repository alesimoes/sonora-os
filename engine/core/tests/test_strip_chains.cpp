// SPDX-License-Identifier: GPL-3.0-or-later
//
// Insert chains on an aux return and on the Master, and the returns' meters,
// through Session::process() (ADR-0244): the return's chain sits between
// its sum and its fader and is compensated against a dry track; its sends
// leave after the chain; the Master's chain sits between the Master's sum
// and its fader; a return's meter reads what the return sends on; a plan
// whose return chain names a bus past the session's, or carries a plugin
// lane, is refused; a session of the largest graph (every track, bus and
// the Master with a chain) plays; a soloed track is heard through its own
// chain and its return's; no heap is touched on the audio thread.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/insert_chain_runner.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

namespace {

using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;
using sonora::ChainBinding;
using sonora::ChainStrip;
using sonora::DelayLinePool;
using sonora::MixLayout;
using sonora::NodeKind;
using sonora::PlaybackPlan;
using sonora::PlanNode;
using sonora::SendBinding;
using sonora::Session;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kMaxCallback = 512;
constexpr uint32_t kNoBus = sonora::kNoBus;

// Exact in float, distinct per frame; times a power of two still exact.
float signal(int64_t t) { return 1.0f + static_cast<float>(t % 4096) / 4096.0f; }

// Each slot's chain doubles its input, `latency_frames` late.
class GainRunner final : public sonora::InsertChainRunner {
public:
    GainRunner(uint32_t slots, uint32_t capacity)
        : cap_(capacity), ring_(static_cast<std::size_t>(slots) * 2 * capacity, 0.0f), pos_(slots, 0) {}
    void begin(uint64_t) noexcept SONORA_RT override {}
    void end() noexcept SONORA_RT override { ++ends; }
    uint32_t block_frames() const noexcept SONORA_RT override { return 0; }
    void skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) out[0][i] = out[1][i] = 0.0f;
    }
    void run(const PlanNode& node, const float* const in[2], float* const out[2], uint32_t frames,
             const sonora::ChainParamEvent*, uint32_t) noexcept SONORA_RT override {
        ++runs;
        float* ring = ring_.data() + static_cast<std::size_t>(node.channel_slot) * 2 * cap_;
        uint32_t pos = pos_[node.channel_slot];
        for (uint32_t i = 0; i < frames; ++i) {
            for (uint32_t c = 0; c < 2; ++c) {
                ring[c * cap_ + pos] = 2.0f * in[c][i];
                out[c][i] = ring[c * cap_ + (pos + cap_ - node.latency_frames) % cap_];
            }
            pos = (pos + 1) % cap_;
        }
        pos_[node.channel_slot] = pos;
    }
    uint64_t runs = 0;
    uint64_t ends = 0;

private:
    uint32_t cap_;
    std::vector<float> ring_;
    std::vector<uint32_t> pos_;
};

ChainBinding chain(uint32_t slot, uint32_t latency) {
    ChainBinding c;
    c.active = true;
    c.chain_id = 500 + slot;
    c.channel_slot = slot;
    c.param_store = slot;
    c.node_state = slot;
    c.latency_frames = latency;
    return c;
}

struct Layout {
    std::vector<ChainBinding> tracks;
    std::vector<SendBinding> sends;
    uint32_t buses = 0;
    std::vector<uint32_t> order;
    std::vector<uint32_t> track_out;
    std::vector<uint32_t> bus_out;
    std::vector<ChainBinding> bus_chains;
    ChainBinding master;
};

struct Rig {
    std::unique_ptr<Session> session;
    std::vector<std::vector<float>> in;
    std::vector<const float*> in_ptrs;
    std::vector<float> out[2];
    float* out_ptrs[2];
    int64_t frame = 0;

    explicit Rig(int tracks, uint32_t max_buses = 4) {
        sonora::SessionConfig cfg;
        cfg.dir = "test_strip_chains_unused";
        cfg.track_count = tracks;
        cfg.ring_seconds = 0.1;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 64;
        cfg.playback.max_block_frames = 256;
        cfg.playback.max_delay_frames = 4096;
        cfg.playback.max_buses = max_buses;
        cfg.playback.max_param_stores = 64;
        session = std::make_unique<Session>(cfg);
        in.assign(tracks, std::vector<float>(kMaxCallback, 0.0f));
        for (auto& v : in) in_ptrs.push_back(v.data());
        for (uint32_t o = 0; o < 2; ++o) {
            out[o].assign(kMaxCallback, 0.0f);
            out_ptrs[o] = out[o].data();
        }
        for (auto& t : session->tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    }

    // Laid out and compensated as engine/control's builder does; mono
    // tracks pan at centre 1 on each side (pan exponent 0).
    PlaybackPlan* plan(Layout l, DelayLinePool& pool) {
        const auto tracks = static_cast<uint32_t>(session->tracks().size());
        l.tracks.resize(tracks);
        l.track_out.resize(tracks, kNoBus);
        l.bus_out.resize(l.buses, kNoBus);
        l.bus_chains.resize(l.buses);
        MixLayout mix;
        mix.bus_count = l.buses;
        mix.bus_order = l.order.data();
        mix.sends = l.sends.data();
        mix.send_count = static_cast<uint32_t>(l.sends.size());
        mix.track_outputs = l.track_out.data();
        mix.bus_outputs = l.bus_out.data();
        mix.bus_chains = l.bus_chains.data();
        mix.master_chain = &l.master;
        const sonora::GraphSize g = sonora::mix_graph_size(tracks, l.tracks.data(), mix);
        sonora::PlanSizes sizes;
        sizes.tracks = tracks;
        sizes.nodes = g.nodes;
        sizes.edges = g.edges;
        PlaybackPlan* p = sonora::create_plan(sizes);
        p->epoch = session->plans().next_epoch();
        p->chunk_frames = 256;
        p->pan_exponent = 0.0f;
        for (uint32_t t = 0; t < tracks; ++t) {
            p->tracks[t].engine_track = t;
            p->tracks[t].channels = 1;
        }
        sonora::layout_mix_graph(*p, l.tracks.data(), mix);
        sonora::compensate(*p, session->max_delay_frames(), pool);
        return p;
    }

    bool publish(PlaybackPlan* p) { return playback_test::publish_plan(*session, p); }

    void block(uint32_t n = kBlock) {
        for (auto& v : in) {
            for (uint32_t i = 0; i < n; ++i) v[i] = signal(frame + i);
        }
        sonora::backend::AudioBlock b{};
        b.inputs = in_ptrs.data();
        b.input_count = static_cast<uint32_t>(in_ptrs.size());
        b.outputs = out_ptrs;
        b.output_count = 2;
        b.nframes = n;
        b.callback_ns = 1'000'000'000 + static_cast<uint64_t>(frame) * 1000;
        t_counting = true;
        session->process(b);
        t_counting = false;
        frame += n;
    }
};

const PlanNode* find(const PlaybackPlan& p, NodeKind kind, ChainStrip strip) {
    for (uint32_t i = 0; i < p.node_count; ++i) {
        if (p.nodes[i].kind == kind && p.nodes[i].strip == strip) return &p.nodes[i];
    }
    return nullptr;
}

uint32_t index_of(const PlaybackPlan& p, const PlanNode* n) {
    return static_cast<uint32_t>(n - p.nodes);
}

// Settles, then checks a block against want(x) on both sides, x the input
// `lag` frames ago.
template <typename F>
bool heard(Rig& rig, uint32_t lag, F want) {
    for (int i = 0; i < 12; ++i) rig.block();
    const int64_t at = rig.frame;
    rig.block();
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float x = signal(at + i - lag);
        for (uint32_t c = 0; c < 2; ++c) {
            if (rig.out[c][i] != want(x)) {
                std::fprintf(stderr, "  frame %u side %u: %g want %g\n", i, c, rig.out[c][i],
                             want(x));
                return false;
            }
        }
    }
    return true;
}

// Track 0 into bus 0, whose chain doubles it 32 frames late; track 1 dry on
// the Master. The dry track waits for the return.
int test_return_chain_is_compensated() {
    Rig rig(2);
    Session& s = *rig.session;
    GainRunner runner(4, 4096);
    s.set_insert_chains(&runner);
    s.tracks()[1]->set_gain(0.5f);
    s.set_aux(0, 0.25f, 0.0f, false);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.buses = 1;
    l.order = {0};
    l.track_out = {0, kNoBus};
    l.bus_chains = {chain(1, 32)};
    PlaybackPlan* p = rig.plan(l, pool);
    const PlanNode* c = find(*p, NodeKind::InsertChain, ChainStrip::Bus);
    CHECK(c != nullptr && c->track == 0 && c->stable_id == (sonora::kAuxChainIdTag | 1u));
    const uint32_t ci = index_of(*p, c);
    // AuxSum -> InsertChain -> AuxFader.
    CHECK(p->nodes[p->edges[c->first_input_edge].from_node].kind == NodeKind::AuxSum);
    CHECK(p->nodes[ci + 1].kind == NodeKind::AuxFader &&
          p->edges[p->nodes[ci + 1].first_input_edge].from_node == ci);
    CHECK(p->compensation_frames == 32 && p->compensation_shortfall_frames == 0);
    CHECK(rig.publish(p));
    reset_heap_counts();
    CHECK(heard(rig, 32, [](float x) { return x * 2.0f * 0.25f + x * 0.5f; }));
    CHECK(runner.runs != 0 && runner.ends != 0);
    CHECK(heap_untouched());
    return 0;
}

// Bus 0's chain doubles; bus 0 sends to bus 1 and plays nothing itself
// (its fader at 0): the send leaves after the chain, so bus 1 hears double.
int test_return_sends_leave_after_the_chain() {
    Rig rig(1);
    Session& s = *rig.session;
    GainRunner runner(4, 4096);
    s.set_insert_chains(&runner);
    s.set_aux(0, 0.0f, 0.0f, false);
    s.set_aux(1, 1.0f, 0.0f, false);
    // Bus 0's strip is engine strip tracks + 0; its send slot 0 at unity.
    s.set_send(1, 0, 1.0f, 0.0f, false, false, true);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.buses = 2;
    l.order = {0, 1};
    l.track_out = {0};
    l.sends = {SendBinding{1, 0, 1}};
    l.bus_chains = {chain(0, 0), ChainBinding{}};
    PlaybackPlan* p = rig.plan(l, pool);
    const PlanNode* c = find(*p, NodeKind::InsertChain, ChainStrip::Bus);
    CHECK(c != nullptr);
    bool from_chain = false;
    for (uint32_t ei = 0; ei < p->edge_count; ++ei) {
        if (p->edges[ei].send != sonora::kNoSend) from_chain = p->edges[ei].from_node == index_of(*p, c);
    }
    CHECK(from_chain);
    CHECK(rig.publish(p));
    reset_heap_counts();
    CHECK(heard(rig, 0, [](float x) { return x * 2.0f; }));
    CHECK(heap_untouched());
    return 0;
}

// The Master's chain doubles the Master's sum before its fader.
int test_master_chain() {
    Rig rig(1);
    Session& s = *rig.session;
    GainRunner runner(4, 4096);
    s.set_insert_chains(&runner);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.master = chain(2, 0);
    PlaybackPlan* p = rig.plan(l, pool);
    const PlanNode* c = find(*p, NodeKind::InsertChain, ChainStrip::Master);
    CHECK(c != nullptr && c->stable_id == sonora::kMasterChainStableId);
    const uint32_t ci = index_of(*p, c);
    CHECK(p->nodes[p->edges[c->first_input_edge].from_node].kind == NodeKind::BusSum);
    CHECK(p->nodes[ci + 1].kind == NodeKind::HardwareOut);
    CHECK(p->last_insert_node == ci);
    CHECK(rig.publish(p));
    reset_heap_counts();
    CHECK(heard(rig, 0, [](float x) { return x * 2.0f; }));
    CHECK(heap_untouched());
    return 0;
}

// A return's meter reads what it sends on, after its fader; the Master's
// meter is not it.
int test_return_meter() {
    Rig rig(1);
    Session& s = *rig.session;
    s.set_aux(1, 0.5f, 0.0f, false);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.buses = 2;
    l.order = {0, 1};
    l.track_out = {1};
    CHECK(rig.publish(rig.plan(l, pool)));
    reset_heap_counts();
    for (int i = 0; i < 12; ++i) rig.block();
    (void)s.aux_meter(1).take_peak(0);
    (void)s.aux_meter(0).take_peak(0);
    rig.block();
    float peak = 0.0f;
    for (uint32_t i = 0; i < kBlock; ++i) peak = std::fmax(peak, rig.out[0][i]);
    CHECK(heap_untouched());
    CHECK(s.aux_meter(1).take_peak(0) == peak);
    CHECK(s.aux_meter(1).take_peak(1) == peak);
    CHECK(s.aux_meter(0).take_peak(0) == 0.0f);
    CHECK(peak > 0.25f);
    return 0;
}

// A bus chain naming a bus the session has no room for, or carrying a
// plugin lane, which gather_lanes() would read a plan track for: refused.
int test_bad_return_chains_are_refused() {
    Rig rig(1, 2);
    Session& s = *rig.session;
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.buses = 1;
    l.order = {0};
    l.bus_chains = {chain(0, 0)};
    PlaybackPlan* p = rig.plan(l, pool);
    PlanNode* c = const_cast<PlanNode*>(find(*p, NodeKind::InsertChain, ChainStrip::Bus));
    CHECK(c != nullptr);
    c->track = 7;
    CHECK(rig.publish(p));
    const uint64_t before = s.invalid_plan_blocks();
    rig.block();
    CHECK(s.invalid_plan_blocks() == before + 1);

    PlaybackPlan* q = rig.plan(l, pool);
    PlanNode* d = const_cast<PlanNode*>(find(*q, NodeKind::InsertChain, ChainStrip::Bus));
    d->plugin_lane_count = 1;
    CHECK(rig.publish(q));
    const uint64_t again = s.invalid_plan_blocks();
    rig.block();
    CHECK(s.invalid_plan_blocks() == again + 1);
    return 0;
}

// The largest graph the session sizes for: every track, every bus and the
// Master with a chain. It plays, it is in bounds, and nothing allocates.
int test_largest_graph_is_sized() {
    constexpr uint32_t kTracks = 3;
    constexpr uint32_t kBuses = 2;
    Rig rig(kTracks, kBuses);
    Session& s = *rig.session;
    GainRunner runner(8, 4096);
    s.set_insert_chains(&runner);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.tracks = {chain(0, 0), chain(1, 0), chain(2, 0)};
    l.buses = kBuses;
    l.order = {0, 1};
    l.track_out = {0, 1, kNoBus};
    l.bus_chains = {chain(3, 0), chain(4, 0)};
    l.master = chain(5, 0);
    PlaybackPlan* p = rig.plan(l, pool);
    CHECK(p->node_count == kTracks * 3 + kBuses * 3 + 3);
    CHECK(rig.publish(p));
    reset_heap_counts();
    const uint64_t before = s.invalid_plan_blocks();
    // Tracks doubled by their chain, buses doubled again, then the Master.
    CHECK(heard(rig, 0, [](float x) { return 2.0f * (x * 4.0f + x * 4.0f + x * 2.0f); }));
    CHECK(s.invalid_plan_blocks() == before);
    CHECK(heap_untouched());
    return 0;
}

// Owner, 2026-11-16: "when I solo a track, the inserts stop working". Track
// 0's chain doubles it and its send feeds bus 0, whose chain doubles again;
// track 1 is dry. Soloed, track 0 is still heard through its own chain and
// through the return's (Pro Tools: a solo never mutes a return); track 1 is
// muted until it is solo safe.
int test_solo_keeps_chains() {
    Rig rig(2);
    Session& s = *rig.session;
    GainRunner runner(4, 4096);
    s.set_insert_chains(&runner);
    s.tracks()[1]->set_gain(0.5f);
    s.set_aux(0, 0.25f, 0.0f, false);
    s.set_send(0, 0, 1.0f, 0.0f, false, false, false);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.buses = 1;
    l.order = {0};
    l.tracks = {chain(0, 0), ChainBinding{}};
    l.sends = {SendBinding{0, 0, 0}};
    l.bus_chains = {chain(1, 0)};
    CHECK(rig.publish(rig.plan(l, pool)));
    CHECK(heard(rig, 0, [](float x) { return x * 2.0f + x * 2.0f * 2.0f * 0.25f + x * 0.5f; }));
    s.tracks()[0]->set_soloed(true);
    reset_heap_counts();
    CHECK(heard(rig, 0, [](float x) { return x * 2.0f + x * 2.0f * 2.0f * 0.25f; }));
    CHECK(heap_untouched());
    s.tracks()[1]->set_solo_safe(true);
    CHECK(heard(rig, 0, [](float x) { return x * 2.0f + x * 2.0f * 2.0f * 0.25f + x * 0.5f; }));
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
    t(test_return_chain_is_compensated);
    t(test_return_sends_leave_after_the_chain);
    t(test_master_chain);
    t(test_return_meter);
    t(test_bad_return_chains_are_refused);
    t(test_largest_graph_is_sized);
    t(test_solo_keeps_chains);
    if (failed != 0) {
        std::fprintf(stderr, "test_strip_chains: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("test_strip_chains: %d passed\n", run);
    return 0;
}
