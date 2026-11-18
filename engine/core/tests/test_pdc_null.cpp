// SPDX-License-Identifier: GPL-3.0-or-later
//
// Automatic delay compensation as a null test through Session::process()
// (ADR-0012 ยง7.3, ADR-0022, ADR-0024, ADR-0060, ADR-0244): the same signal
// on two tracks, one behind latent inserts, the other polarity-inverted by
// its fader, cancels to silence wherever the two meet: on the Master, through
// a send into a return that has its own latent chain, and through a bus into
// a bus. An output path plays the moment the Master does, the Master's own
// chain included. No heap is touched on the audio thread.
#include <cstdio>
#include <memory>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/device_alignment.h"
#include "sonora/insert_chain_runner.h"
#include "sonora/plan_graph.h"
#include "sonora/session.h"

namespace {

using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using playback_test::t_counting;
using sonora::ChainBinding;
using sonora::DelayLinePool;
using sonora::MixLayout;
using sonora::PlaybackPlan;
using sonora::PlanNode;
using sonora::SendBinding;
using sonora::Session;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kMaxCallback = 512;
constexpr uint32_t kNoBus = sonora::kNoBus;
constexpr uint32_t kOutputs = 4;

// Exact in float, distinct per frame, so a misalignment of one frame shows.
float signal(int64_t t) { return 1.0f + static_cast<float>(t % 4096) / 4096.0f; }

// Each slot's chain passes its input through, `latency_frames` late, as a
// plugin reporting that latency does.
class DelayRunner final : public sonora::InsertChainRunner {
public:
    DelayRunner(uint32_t slots, uint32_t capacity)
        : cap_(capacity), ring_(static_cast<std::size_t>(slots) * 2 * capacity, 0.0f), pos_(slots, 0) {}
    void begin(uint64_t) noexcept SONORA_RT override {}
    void end() noexcept SONORA_RT override {}
    uint32_t block_frames() const noexcept SONORA_RT override { return 0; }
    void skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT override {
        for (uint32_t i = 0; i < frames; ++i) out[0][i] = out[1][i] = 0.0f;
    }
    void run(const PlanNode& node, const float* const in[2], float* const out[2], uint32_t frames,
             const sonora::ChainParamEvent*, uint32_t) noexcept SONORA_RT override {
        float* ring = ring_.data() + static_cast<std::size_t>(node.channel_slot) * 2 * cap_;
        uint32_t pos = pos_[node.channel_slot];
        for (uint32_t i = 0; i < frames; ++i) {
            for (uint32_t c = 0; c < 2; ++c) {
                ring[c * cap_ + pos] = in[c][i];
                out[c][i] = ring[c * cap_ + (pos + cap_ - node.latency_frames) % cap_];
            }
            pos = (pos + 1) % cap_;
        }
        pos_[node.channel_slot] = pos;
    }

private:
    uint32_t cap_;
    std::vector<float> ring_;
    std::vector<uint32_t> pos_;
};

ChainBinding latent(uint32_t slot, uint32_t latency) {
    ChainBinding c;
    c.active = true;
    c.chain_id = 300 + slot;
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
    std::vector<uint16_t> bus_hw;
    std::vector<ChainBinding> bus_chains;
    ChainBinding master;
};

struct Rig {
    std::unique_ptr<Session> session;
    DelayRunner runner{8, 4096};
    std::vector<std::vector<float>> in;
    std::vector<const float*> in_ptrs;
    std::vector<float> out[kOutputs];
    float* out_ptrs[kOutputs];
    int64_t frame = 0;
    // Frames by which each input's device delivers the signal late.
    int64_t in_lag[8] = {};
    std::vector<sonora::DeviceLatency> devices;
    uint32_t pad_frames;

    explicit Rig(int tracks, uint32_t pad = 0) : pad_frames(pad) {
        sonora::SessionConfig cfg;
        cfg.dir = "test_pdc_null_unused";
        cfg.track_count = tracks;
        cfg.ring_seconds = 0.1;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 64;
        cfg.playback.max_block_frames = 256;
        cfg.playback.max_delay_frames = 4096;
        cfg.playback.max_buses = 4;
        cfg.playback.max_param_stores = 64;
        cfg.playback.device_pad_inputs = static_cast<uint32_t>(tracks);
        cfg.playback.device_pad_outputs = kOutputs;
        cfg.playback.max_device_pad_frames = pad;
        session = std::make_unique<Session>(cfg);
        session->set_insert_chains(&runner);
        in.assign(tracks, std::vector<float>(kMaxCallback, 0.0f));
        for (auto& v : in) in_ptrs.push_back(v.data());
        for (uint32_t o = 0; o < kOutputs; ++o) {
            out[o].assign(kMaxCallback, 0.0f);
            out_ptrs[o] = out[o].data();
        }
        for (auto& t : session->tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    }

    // Laid out and compensated as engine/control's builder does; mono tracks
    // pan at centre 1 on each side (pan exponent 0).
    PlaybackPlan* plan(Layout l, DelayLinePool& pool) {
        const auto tracks = static_cast<uint32_t>(session->tracks().size());
        l.tracks.resize(tracks);
        l.track_out.resize(tracks, kNoBus);
        l.bus_out.resize(l.buses, kNoBus);
        l.bus_hw.resize(l.buses, sonora::kNoHardware);
        l.bus_chains.resize(l.buses);
        MixLayout mix;
        mix.bus_count = l.buses;
        mix.bus_order = l.order.data();
        mix.sends = l.sends.data();
        mix.send_count = static_cast<uint32_t>(l.sends.size());
        mix.track_outputs = l.track_out.data();
        mix.bus_outputs = l.bus_out.data();
        mix.bus_hardware = l.bus_hw.data();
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
        p->devices = sonora::align_devices(devices.data(), static_cast<uint32_t>(devices.size()),
                                           p->compensation_frames, pad_frames);
        return p;
    }

    bool publish(PlaybackPlan* p) { return playback_test::publish_plan(*session, p); }

    void block() {
        for (std::size_t c = 0; c < in.size(); ++c) {
            for (uint32_t i = 0; i < kBlock; ++i) in[c][i] = signal(frame + i - in_lag[c]);
        }
        sonora::backend::AudioBlock b{};
        b.inputs = in_ptrs.data();
        b.input_count = static_cast<uint32_t>(in_ptrs.size());
        b.outputs = out_ptrs;
        b.output_count = kOutputs;
        b.nframes = kBlock;
        b.callback_ns = 1'000'000'000 + static_cast<uint64_t>(frame) * 1000;
        t_counting = true;
        session->process(b);
        t_counting = false;
        frame += kBlock;
    }

    // Past the ramps and the delay lines' fill.
    void settle() {
        const uint32_t frames = session->edge_ramp_frames() + 4096 + 2 * kBlock;
        for (uint32_t f = 0; f < frames; f += kBlock) block();
    }
};

// Plays `blocks` blocks and checks output `o` against want(t), t the frame
// each output frame was played at.
template <typename F>
bool heard(Rig& rig, uint32_t o, F want, int blocks = 6) {
    for (int blk = 0; blk < blocks; ++blk) {
        const int64_t at = rig.frame;
        rig.block();
        for (uint32_t i = 0; i < kBlock; ++i) {
            const float w = want(at + i);
            if (rig.out[o][i] != w) {
                std::fprintf(stderr, "  out %u frame %lld: %g, want %g\n", o,
                             static_cast<long long>(at + i), rig.out[o][i], w);
                return false;
            }
        }
    }
    return true;
}

const auto silence = [](int64_t) { return 0.0f; };

// The plain case: a track behind 2 x 100-frame inserts and a dry,
// polarity-inverted copy on the Master null.
int test_latent_and_dry_tracks_null_on_the_master() {
    Rig rig(2);
    Session& s = *rig.session;
    s.tracks()[1]->set_gain(-1.0f);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.tracks = {latent(0, 200)};
    PlaybackPlan* p = rig.plan(l, pool);
    CHECK(p->compensation_frames == 200 && p->compensation_shortfall_frames == 0);
    CHECK(rig.publish(p));
    reset_heap_counts();
    rig.settle();
    CHECK(heard(rig, 0, silence));
    CHECK(heard(rig, 1, silence));
    CHECK(heap_untouched());
    return 0;
}

// Parallel paths: each track plays direct and through a send into a return
// whose own chain adds 50 frames; the latent track's insert is 100. The
// direct and the send paths of both tracks meet aligned, so the inverted
// copy nulls the whole mix.
int test_direct_and_aux_paths_null() {
    for (int post = 0; post < 2; ++post) {
        Rig rig(2);
        Session& s = *rig.session;
        // Pre-fader the send keeps its own polarity: invert it there too.
        s.tracks()[1]->set_gain(-1.0f);
        s.set_send(0, 0, 1.0f, 0.0f, false, false, post == 0);
        s.set_send(1, 0, post ? 1.0f : -1.0f, 0.0f, false, false, post == 0);
        s.set_aux(0, 1.0f, 0.0f, false);
        DelayLinePool pool(s.delay_lines());
        Layout l;
        l.tracks = {latent(0, 100)};
        l.sends = {{0, 0, 0}, {1, 0, 0}};
        l.buses = 1;
        l.order = {0};
        l.bus_chains = {latent(1, 50)};
        PlaybackPlan* p = rig.plan(l, pool);
        CHECK(p->compensation_frames == 150 && p->compensation_shortfall_frames == 0);
        CHECK(rig.publish(p));
        reset_heap_counts();
        rig.settle();
        CHECK(heard(rig, 0, silence));
        CHECK(heard(rig, 1, silence));
        CHECK(heap_untouched());
    }
    return 0;
}

// Submix routing: the latent track goes to bus 1, bus 1 into bus 0 (which
// carries a 30-frame chain), bus 0 to the Master; the inverted copy goes
// to the Master direct.
int test_bus_into_bus_nulls_against_a_direct_track() {
    Rig rig(2);
    Session& s = *rig.session;
    s.tracks()[1]->set_gain(-1.0f);
    s.set_aux(0, 1.0f, 0.0f, false);
    s.set_aux(1, 1.0f, 0.0f, false);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.tracks = {latent(0, 100)};
    l.buses = 2;
    l.order = {1, 0};
    l.track_out = {1, kNoBus};
    l.bus_out = {kNoBus, 0};
    l.bus_chains = {latent(1, 30), ChainBinding{}};
    PlaybackPlan* p = rig.plan(l, pool);
    CHECK(p->compensation_frames == 130 && p->compensation_shortfall_frames == 0);
    CHECK(rig.publish(p));
    reset_heap_counts();
    rig.settle();
    CHECK(heard(rig, 0, silence));
    CHECK(heard(rig, 1, silence));
    CHECK(heap_untouched());
    return 0;
}

// A latent Master chain delays the whole mix, and an output path (a
// track's direct hardware output) waits for it: the Master on 1-2 and the
// path on 3-4 play the same frame, the 100-frame track insert plus the
// 40-frame Master chain late.
int test_output_path_waits_for_the_master_chain() {
    Rig rig(2);
    Session& s = *rig.session;
    s.set_aux(0, 1.0f, 0.0f, false);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.tracks = {latent(0, 100)};
    l.buses = 1;
    l.order = {0};
    l.track_out = {kNoBus, 0};
    l.bus_hw = {2};
    l.master = latent(2, 40);
    PlaybackPlan* p = rig.plan(l, pool);
    CHECK(p->compensation_frames == 140 && p->compensation_shortfall_frames == 0);
    CHECK(rig.publish(p));
    reset_heap_counts();
    rig.settle();
    const auto late = [](int64_t t) { return signal(t - 140); };
    CHECK(heard(rig, 0, late));
    CHECK(heard(rig, 2, late));
    CHECK(heard(rig, 3, late));
    CHECK(heap_untouched());
    return 0;
}

// The owner's rule (plan drivers.multi_interface ง0.3): tracks behind 3, 7
// and 15 ms of plug-in latency at 48 kHz are delayed +12, +8 and +0 ms, so
// the same signal on all three lands on the Master on the same sample.
int test_3_7_15_ms_tracks_land_on_the_same_sample() {
    Rig rig(3);
    Session& s = *rig.session;
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.tracks = {latent(0, 144), latent(1, 336), latent(2, 720)};
    PlaybackPlan* p = rig.plan(l, pool);
    CHECK(p->compensation_frames == 720 && p->compensation_shortfall_frames == 0);
    uint32_t delay[3] = {9999, 9999, 9999};
    for (uint32_t e = 0; e < p->edge_count; ++e) {
        const sonora::PlanEdge& edge = p->edges[e];
        if (p->nodes[edge.to_node].kind != sonora::NodeKind::BusSum) continue;
        const uint32_t t = p->nodes[edge.from_node].track;
        if (t < 3) delay[t] = edge.delay_frames;
    }
    CHECK(delay[0] == 576 && delay[1] == 384 && delay[2] == 0);
    CHECK(rig.publish(p));
    reset_heap_counts();
    rig.settle();
    const auto three = [](int64_t t) {
        const float v = signal(t - 720);
        return (v + v) + v;
    };
    CHECK(heard(rig, 0, three));
    CHECK(heard(rig, 1, three));
    CHECK(heap_untouched());
    return 0;
}

// A plug-in that reports 0 and then a value (or any runtime change) is a new
// plan: compensation is recomputed off the audio thread and the swap keeps
// the mix aligned, with no allocation in process().
int test_latency_reported_late_realigns() {
    Rig rig(2);
    Session& s = *rig.session;
    s.tracks()[1]->set_gain(-1.0f);
    DelayLinePool pool(s.delay_lines());
    Layout l;
    l.tracks = {latent(0, 0)};
    PlaybackPlan* p = rig.plan(l, pool);
    CHECK(p->compensation_frames == 0);
    CHECK(rig.publish(p));
    rig.settle();
    CHECK(heard(rig, 0, silence));
    l.tracks = {latent(0, 144)};
    p = rig.plan(l, pool);
    CHECK(p->compensation_frames == 144);
    CHECK(rig.publish(p));
    reset_heap_counts();
    rig.settle();
    CHECK(heard(rig, 0, silence));
    CHECK(heap_untouched());
    return 0;
}

// Two interfaces (ADR-0289 ง3): input 0 and outputs 0-1 on Interface 1 (in
// 40, out 30), input 1 and outputs 2-3 on Interface 2 (in 90, out 70).
// Inputs are padded to 90 and outputs to 70 through the plan the session
// adopted: an inverted copy across the two interfaces nulls, and the Master
// on Interface 1 and a hardware path on Interface 2 are heard together.
int test_two_interfaces_align_in_the_session() {
    for (int inverted = 0; inverted < 2; ++inverted) {
        Rig rig(2, 512);
        Session& s = *rig.session;
        rig.in_lag[0] = 40;
        rig.in_lag[1] = 90;
        rig.devices.resize(2);
        rig.devices[0] = {40, 30, 0, 0, 1, 0, 2};
        rig.devices[1] = {90, 70, 0, 1, 1, 2, 2};
        DelayLinePool pool(s.delay_lines());
        Layout l;
        if (inverted) {
            s.tracks()[1]->set_gain(-1.0f);
        } else {
            s.set_aux(0, 1.0f, 0.0f, false);
            l.buses = 1;
            l.order = {0};
            l.track_out = {kNoBus, 0};
            l.bus_hw = {2};
        }
        PlaybackPlan* p = rig.plan(l, pool);
        CHECK(p->devices.input_pad[0] == 50 && p->devices.output_pad[0] == 40);
        CHECK(p->devices.record_latency == 160);
        CHECK(rig.publish(p));
        reset_heap_counts();
        rig.settle();
        if (inverted) {
            CHECK(heard(rig, 0, silence));
        } else {
            // Heard at +30 and +70: both at t - 160.
            CHECK(heard(rig, 0, [](int64_t t) { return signal(t - 130); }));
            CHECK(heard(rig, 2, [](int64_t t) { return signal(t - 90); }));
        }
        CHECK(heap_untouched());
    }
    return 0;
}

}  // namespace

int main() {
    std::printf("pdc_null: heap counter covers %s\n", playback_test::heap_counter_scope());
    if (test_latent_and_dry_tracks_null_on_the_master()) return 1;
    if (test_direct_and_aux_paths_null()) return 1;
    if (test_bus_into_bus_nulls_against_a_direct_track()) return 1;
    if (test_output_path_waits_for_the_master_chain()) return 1;
    if (test_3_7_15_ms_tracks_land_on_the_same_sample()) return 1;
    if (test_latency_reported_late_realigns()) return 1;
    if (test_two_interfaces_align_in_the_session()) return 1;
    std::printf("pdc_null: ok\n");
    return 0;
}
