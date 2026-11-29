// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginClient's audio-thread half against a scripted host in this process:
// a real channel region (contracts/plugin layout 1), stepped by hand so that
// every case is exact. tests/test_plugin_client_host.cpp does the same
// against the real sonora-plugin-host process.
//
//   numbering     blocks per channel from 1, with no gaps
//   depth 1       the output is the previous callback's block, bit for bit
//   misses        fade-out of the last sample over 64 frames, then silence;
//                 ramp-in; a late host costs two counted misses
//   removal       8 counted misses remove the channel, culprit from the streak
//   swap (M5)     the switch's silent block fades, ramps, and is not counted
//   H1            a plan naming a reassigned slot reads and writes nothing
//   NaN guard     a non-finite sample makes the block a miss and a fault
//   parameters    tagged with the block submitted; held while the host is
//                 busy, written before the next submit, never early
//   A2.2, A2.5    the per-callback copy budget; stores by index
//   frame count   a callback of another size submits nothing
//   keys          a key reaches the last planes and is never played
#include "sonora/platform/process.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/plugin_client/plugin_client.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <atomic>
#include <chrono>
#include <limits>
#include <thread>
#include <vector>

#if defined(__has_feature)
#if __has_feature(realtime_sanitizer)
#include <sanitizer/rtsan_interface.h>
#define SONORA_TEST_RTSAN 1
#endif
#endif

#ifdef __linux__
#include <sys/stat.h>
#endif

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

using namespace sonora;
using namespace sonora::plugin_client;

namespace {

constexpr uint32_t kBlock = 128;
constexpr uint32_t kMaxFrames = 256;

static_assert(!plugin::kHostWakeEnabled, "the wake ships gated off (ADR-0012 §1.4)");

// A channel region and the host's side of it, driven by the test.
class ScriptedHost {
public:
    ScriptedHost(uint32_t channels, std::vector<uint32_t> params) : params_(std::move(params)) {
        map_ = plugin::make_param_map(params_.data(), uint32_t(params_.size()));
        layout_ = plugin::make_layout(channels, kMaxFrames, map_.param_slots);
        bytes_ = plugin::align_up(layout_.region_size, plugin::kCacheLine);
        base_ = std::aligned_alloc(plugin::kCacheLine, bytes_);
        std::memset(base_, 0, bytes_);
        h = plugin::init_header(base_, layout_, 48000, kBlock, uint32_t(params_.size()), params_.data(), 0);
        applied_ = std::vector<std::atomic<float>>(map_.param_slots);
        values_.applied = applied_.data();
    }
    ~ScriptedHost() { std::free(base_); }
    ScriptedHost(const ScriptedHost&) = delete;
    ScriptedHost& operator=(const ScriptedHost&) = delete;

    ChannelBinding binding(uint32_t latency = kBlock) const { return {base_, layout_, map_, latency}; }

    bool pending() const { return h->submitted_block.load() != h->completed_block.load(); }

    // Processes the submitted block: parameters by the contract's own
    // algorithm, then out = gain * in (+ `poison` at frame 5 when set).
    void complete(float gain = 1.f, float poison = 0.f, bool use_poison = false) {
        const uint64_t block = h->submitted_block.load(std::memory_order_acquire);
        if (block == h->completed_block.load()) return;
        delivered.clear();
        replaced.clear();
        // consume_block_params is SONORA_RT, so under RTSan these test
        // recorders, which allocate, run with RTSan off.
        plugin::consume_block_params(
            *h, plugin::value_table(base_, layout_), map_, values_, block, h->submitted_frames.load(),
            [&](uint32_t i, uint32_t p, uint32_t off, float v) {
#ifdef SONORA_TEST_RTSAN
                const __rtsan::ScopedDisabler test_recorder_allocates;
#endif
                delivered.push_back({block, i, p, off, v});
                return true;
            },
            [&](uint32_t i, uint32_t p, float v) {
#ifdef SONORA_TEST_RTSAN
                const __rtsan::ScopedDisabler test_recorder_allocates;
#endif
                replaced.push_back({block, i, p, 0, v});
                return true;
            });
        for (uint32_t c = 0; c < layout_.channels; ++c) {
            const float* in = plugin::input_plane(base_, layout_, c);
            float* out = plugin::output_plane(base_, layout_, c);
            for (uint32_t i = 0; i < kBlock; ++i) out[i] = gain * in[i];
            if (use_poison) out[5] = poison;
        }
        h->completed_block.store(block, std::memory_order_release);
    }

    // A keyed chain as sonora_test#key runs it: each signal output is the
    // key, and the key channels' output planes get `junk`, which the
    // contract says the engine never reads.
    void complete_keyed(uint32_t signal, float junk) {
        const uint64_t block = h->submitted_block.load(std::memory_order_acquire);
        if (block == h->completed_block.load()) return;
        const uint32_t keys = layout_.channels - signal;
        for (uint32_t c = 0; c < layout_.channels; ++c) {
            float* out = plugin::output_plane(base_, layout_, c);
            const float* key = plugin::input_plane(base_, layout_, signal + (c < keys ? c : keys - 1));
            for (uint32_t i = 0; i < kBlock; ++i) out[i] = c < signal ? key[i] : junk;
        }
        h->completed_block.store(block, std::memory_order_release);
    }

    const float* input(uint32_t c) const { return plugin::input_plane(base_, layout_, c); }
    std::atomic<float>* table() const { return plugin::value_table(base_, layout_); }

    plugin::ChannelHeader* h = nullptr;
    std::vector<plugin::ParamChange> delivered, replaced;

private:
    std::vector<uint32_t> params_;
    plugin::ParamMap map_;
    plugin::Layout layout_;
    std::size_t bytes_ = 0;
    void* base_ = nullptr;
    std::vector<std::atomic<float>> applied_;
    plugin::HostValues values_;
};

// One mono node's buffers and a deterministic input per callback.
struct Mono {
    std::vector<float> in = std::vector<float>(kBlock), out = std::vector<float>(kBlock);
    const float* ip[1];
    float* op[1];
    Mono() {
        ip[0] = in.data();
        op[0] = out.data();
    }
    void fill(uint64_t callback) {
        for (uint32_t i = 0; i < kBlock; ++i) in[i] = float(int((callback * kBlock + i) % 1000) - 500) / 1000.f;
    }
    void constant(float v) { std::fill(in.begin(), in.end(), v); }
};

struct Rig {
    ClientConfig cfg;
    PluginClient client;
    explicit Rig(ClientConfig c = {}) : cfg(c), client(fixed(c)) {}
    static ClientConfig fixed(ClientConfig c) {
        c.max_channels = c.max_channels > 8 ? 8 : c.max_channels;
        c.max_stores = c.max_stores > 8 ? 8 : c.max_stores;
        c.max_nodes = c.max_nodes > 8 ? 8 : c.max_nodes;
        return c;
    }
    // A host on a fresh slot, its store and node reset; the node's ref.
    InsertChainRef bind(ScriptedHost& host, uint32_t store, uint32_t node, uint32_t channels,
                        const plugin::ParamMap& map) {
        const uint32_t slot = client.acquire_slot();
        client.reset_store(store, map, nullptr, nullptr);
        client.reset_node(node);
        InsertChainRef r;
        r.channel_slot = slot;
        r.channel_generation = client.assign(slot, host.binding());
        r.param_store = store;
        r.node_state = node;
        r.channels = channels;
        return r;
    }
    Outcome step(const InsertChainRef& r, Mono& m, const ParamEvent* ev = nullptr, uint32_t n = 0,
                 uint32_t frames = kBlock) {
        client.begin_callback(0);
        const Outcome o = client.process_chain(r, m.ip, m.op, frames, ev, n);
        client.end_callback();
        return o;
    }
    void tail(const InsertChainRef& r, Mono& m) {
        client.begin_callback(0);
        client.process_tail(r, m.ip, m.op, kBlock);
        client.end_callback();
    }
};

// The reference of the node `r` played through once its chain is gone.
InsertChainRef tail_of(const InsertChainRef& r) {
    InsertChainRef t;
    t.node_state = r.node_state;
    t.channels = r.channels;
    t.prev_slot = r.channel_slot;
    t.prev_generation = r.channel_generation;
    return t;
}

plugin::ParamMap map_of(std::vector<uint32_t> counts) {
    return plugin::make_param_map(counts.data(), uint32_t(counts.size()));
}

bool same(const float* a, const float* b, uint32_t n) { return std::memcmp(a, b, n * sizeof(float)) == 0; }

void blocks_are_numbered_from_one_and_collected_one_block_later() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    std::vector<float> previous(kBlock);
    for (uint64_t cb = 1; cb <= 20; ++cb) {
        m.fill(cb);
        const Outcome o = rig.step(r, m);
        CHECK(host.h->submitted_block.load() == cb);
        CHECK(host.h->submitted_frames.load() == kBlock);
        CHECK(same(host.input(0), m.in.data(), kBlock));
        if (cb == 1) {
            // Nothing was submitted before: silence, and not the host's miss.
            CHECK(o == Outcome::Missed);
            for (float x : m.out) CHECK(x == 0.f);
        } else if (cb == 2) {
            // The first block played comes in from 0 (ADR-0012 §3).
            CHECK(o == Outcome::Collected);
            for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == previous[i] * (float(i) / float(kBlock)));
        } else {
            CHECK(o == Outcome::Collected);
            CHECK(same(m.out.data(), previous.data(), kBlock));
        }
        previous = m.in;
        host.complete();
    }
    const SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.submitted == 20 && st.collected == 19 && st.misses == 0 && st.streak == 0);
    CHECK(st.latency_frames == kBlock && rig.client.latency_frames(r.channel_slot) == kBlock);
}

void a_miss_fades_the_last_sample_out_and_a_late_host_costs_two() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 4; ++i) {
        rig.step(r, m);
        host.complete();
    }
    CHECK(m.out[kBlock - 1] == 0.5f);
    // The host does not finish this callback's block in time.
    CHECK(rig.step(r, m) == Outcome::Collected);
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const uint32_t k = i + 1;
        const float want = k < kFadeFrames ? 0.5f * (float(kFadeFrames - k) / float(kFadeFrames)) : 0.f;
        CHECK(m.out[i] == want);
    }
    CHECK(m.out[0] == 0.5f * 63.f / 64.f && m.out[kFadeFrames - 1] == 0.f);
    SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.misses == 1 && st.streak == 1 && st.busy_skips == 1);
    const uint64_t submitted = host.h->submitted_block.load();
    // It finishes late: that block is discarded, never played a block late.
    host.complete();
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (float x : m.out) CHECK(x == 0.f);
    CHECK(host.h->submitted_block.load() == submitted + 1);
    st = rig.client.slot_status(r.channel_slot);
    CHECK(st.misses == 2 && st.streak == 2);
    host.complete();
    // Recovery ramps in from 0, and the streak ends.
    CHECK(rig.step(r, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.5f * (float(i) / float(kBlock)));
    CHECK(rig.client.slot_status(r.channel_slot).streak == 0);
}

// The culprit is named by the control thread (SupervisedChain::culprit,
// plugin_client_host_miss), which samples current_instance; the audio
// thread never reads that word (auditor L1 on PR #49).
void eight_misses_remove_the_channel() {
    Rig rig;
    ScriptedHost host(1, {1, 1, 1});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({1, 1, 1}));
    Mono m;
    rig.step(r, m);
    host.complete();
    rig.step(r, m);
    Outcome o = Outcome::Collected;
    int callbacks = 0;
    while (o != Outcome::Removed && callbacks < 20) {
        o = rig.step(r, m);
        ++callbacks;
    }
    CHECK(o == Outcome::Removed);
    CHECK(callbacks == int(kMaxConsecutiveMisses));
    SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.removed && rig.client.removed(r.channel_slot));
    CHECK(st.misses == kMaxConsecutiveMisses && st.streak == kMaxConsecutiveMisses);
    // Removed: silence, nothing more submitted even once the host is idle.
    host.complete();
    const uint64_t submitted = host.h->submitted_block.load();
    for (int i = 0; i < 5; ++i) {
        CHECK(rig.step(r, m) == Outcome::Removed);
        for (float x : m.out) CHECK(x == 0.f);
    }
    CHECK(host.h->submitted_block.load() == submitted);
}

void a_swap_fades_out_ramps_in_and_is_not_a_miss() {
    Rig rig;
    ScriptedHost old_host(1, {0}), new_host(1, {0});
    const plugin::ParamMap map = map_of({0});
    const InsertChainRef old_ref = rig.bind(old_host, 0, 0, 1, map);
    Mono m;
    m.constant(0.25f);
    for (int i = 0; i < 3; ++i) {
        rig.step(old_ref, m);
        old_host.complete();
    }
    // Make-before-break: the new host is Ready, the plan moves the same
    // node (same node state, same store) to the new slot.
    InsertChainRef new_ref = old_ref;
    new_ref.channel_slot = rig.client.acquire_slot();
    new_ref.channel_generation = rig.client.assign(new_ref.channel_slot, new_host.binding());
    CHECK(rig.step(new_ref, m) == Outcome::Missed);
    // Not a hard cut: the node's fade state carried over the swap (M5).
    CHECK(m.out[0] == 0.25f * 63.f / 64.f);
    SlotStatus st = rig.client.slot_status(new_ref.channel_slot);
    CHECK(st.misses == 0 && st.streak == 0 && st.submitted == 1);
    CHECK(new_host.h->submitted_block.load() == 1);
    new_host.complete();
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f * (float(i) / float(kBlock)));
    // The old channel's in-flight block was discarded, its slot untouched.
    CHECK(rig.client.slot_status(old_ref.channel_slot).misses == 0);
}

// ADR-0012, amendment of 2026-11-29: a chain rebuilt by an edit comes on a
// new slot, store and node, its plan naming the channel it replaces. The
// first callback plays the old channel's block and feeds both, the second
// crossfades old to new, and nothing is silent or counted as a miss.
void an_edit_swap_bridges_from_the_old_channel_to_the_new() {
    Rig rig;
    ScriptedHost old_host(1, {0}), new_host(1, {0});
    const plugin::ParamMap map = map_of({0});
    const InsertChainRef old_ref = rig.bind(old_host, 0, 0, 1, map);
    Mono m;
    m.constant(0.25f);
    for (int i = 0; i < 3; ++i) {
        rig.step(old_ref, m);
        old_host.complete();
    }
    InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
    new_ref.prev_slot = old_ref.channel_slot;
    new_ref.prev_generation = old_ref.channel_generation;

    // K: the old channel's block, whole; both channels given this one.
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
    CHECK(old_host.h->submitted_block.load() == 4);
    CHECK(new_host.h->submitted_block.load() == 1);
    old_host.complete();
    new_host.complete(0.5f);

    // K + 1: old to new across the block.
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float t = float(i + 1) / float(kBlock);
        CHECK(std::fabs(m.out[i] - (0.25f * (1.f - t) + 0.125f * t)) < 1e-6f);
    }
    // The old channel is left alone from here on.
    CHECK(old_host.h->submitted_block.load() == 4);
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.125f);
    CHECK(old_host.h->submitted_block.load() == 4);
    CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);
    CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 0);
    CHECK(rig.client.slot_status(old_ref.channel_slot).misses == 0);
}

// A new host that is late keeps the old one playing, a block at a time, and
// the crossfade comes when its first block does; an old channel that has
// been retired is never read, and the node falls back to its ramp.
void a_bridge_waits_for_the_new_host_and_never_reads_a_retired_slot() {
    Rig rig;
    ScriptedHost old_host(1, {0}), new_host(1, {0});
    const plugin::ParamMap map = map_of({0});
    const InsertChainRef old_ref = rig.bind(old_host, 0, 0, 1, map);
    Mono m;
    m.constant(0.25f);
    for (int i = 0; i < 3; ++i) {
        rig.step(old_ref, m);
        old_host.complete();
    }
    InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
    new_ref.prev_slot = old_ref.channel_slot;
    new_ref.prev_generation = old_ref.channel_generation;
    for (int k = 0; k < 3; ++k) {
        // The new host has not answered: the old one is heard.
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
        old_host.complete();
    }
    // Its first block came late and is discarded, as any late block; the
    // next one is on time and is crossfaded into.
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
    old_host.complete();
    new_host.complete(0.5f);
    CHECK(rig.step(new_ref, m) == Outcome::Collected);
    CHECK(std::fabs(m.out[kBlock - 1] - 0.125f) < 1e-6f);
    CHECK(m.out[0] > 0.24f);
    CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);

    // Another edit, whose plan names a slot already retired (a plan the
    // builder would not make): its region is not touched.
    ScriptedHost third(1, {0});
    InsertChainRef third_ref = rig.bind(third, 2, 2, 1, map);
    third_ref.prev_slot = old_ref.channel_slot;
    third_ref.prev_generation = old_ref.channel_generation;
    rig.client.retire(old_ref.channel_slot);
    const uint64_t old_blocks = old_host.h->submitted_block.load();
    CHECK(rig.step(third_ref, m) == Outcome::Missed);
    CHECK(old_host.h->submitted_block.load() == old_blocks);
    third.complete();
    CHECK(rig.step(third_ref, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f * (float(i) / float(kBlock)));
}

// A host that dies in the middle of a bridge. The old one: its block never
// comes, the new one's is played as it is, nothing waits. The new one: the
// old keeps playing for kBridgeBlocks callbacks, then fades out as any
// miss does, and from there the new host's misses are counted.
void a_host_that_dies_in_a_bridge_stalls_nothing() {
    {
        Rig rig;
        ScriptedHost old_host(1, {0}), new_host(1, {0});
        const plugin::ParamMap map = map_of({0});
        const InsertChainRef old_ref = rig.bind(old_host, 0, 0, 1, map);
        Mono m;
        m.constant(0.25f);
        for (int i = 0; i < 3; ++i) {
            rig.step(old_ref, m);
            old_host.complete();
        }
        InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
        new_ref.prev_slot = old_ref.channel_slot;
        new_ref.prev_generation = old_ref.channel_generation;
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        // The old host is gone before its next block.
        new_host.complete(0.5f);
        CHECK(rig.step(new_ref, m) == Outcome::Collected);
        for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.125f);
        CHECK(rig.client.node_status(new_ref.node_state).silent_blocks == 0);
    }
    {
        Rig rig;
        ScriptedHost old_host(1, {0}), new_host(1, {0});
        const plugin::ParamMap map = map_of({0});
        const InsertChainRef old_ref = rig.bind(old_host, 0, 0, 1, map);
        Mono m;
        m.constant(0.25f);
        for (int i = 0; i < 3; ++i) {
            rig.step(old_ref, m);
            old_host.complete();
        }
        InsertChainRef new_ref = rig.bind(new_host, 1, 1, 1, map);
        new_ref.prev_slot = old_ref.channel_slot;
        new_ref.prev_generation = old_ref.channel_generation;
        // The new host never answers its first block.
        for (uint32_t k = 0; k < kBridgeBlocks; ++k) {
            CHECK(rig.step(new_ref, m) == Outcome::Collected);
            for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
            old_host.complete();
        }
        CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 0);
        CHECK(rig.step(new_ref, m) == Outcome::Missed);
        CHECK(m.out[0] == 0.25f * 63.f / 64.f);
        CHECK(rig.client.slot_status(new_ref.channel_slot).misses == 1);
        const uint64_t old_blocks = old_host.h->submitted_block.load();
        rig.step(new_ref, m);
        CHECK(old_host.h->submitted_block.load() == old_blocks);
    }
}

// The last insert removed (process_tail): the host's last block is heard
// whole, it is given one more, and that one is crossfaded into the dry
// input; then the node is the input. No block is silent and none is a miss.
void a_removed_chain_is_played_out_into_the_dry_signal() {
    Rig rig;
    ScriptedHost host(1, {0});
    const plugin::ParamMap map = map_of({0});
    const InsertChainRef ref = rig.bind(host, 0, 0, 1, map);
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(ref, m);
        host.complete(0.5f);
    }
    const InsertChainRef tail = tail_of(ref);
    // The channel's first callback had nothing to collect: that one is its.
    const uint64_t silent = rig.client.node_status(ref.node_state).silent_blocks;
    rig.tail(tail, m);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.25f);
    CHECK(host.h->submitted_block.load() == 4);
    CHECK(same(host.input(0), m.in.data(), kBlock));
    host.complete(0.5f);
    rig.tail(tail, m);
    for (uint32_t i = 0; i < kBlock; ++i) {
        const float t = float(i + 1) / float(kBlock);
        CHECK(std::fabs(m.out[i] - (0.25f * (1.f - t) + 0.5f * t)) < 1e-6f);
    }
    CHECK(host.h->submitted_block.load() == 4);
    for (int k = 0; k < 3; ++k) {
        m.fill(uint64_t(k));
        rig.tail(tail, m);
        CHECK(same(m.out.data(), m.in.data(), kBlock));
    }
    CHECK(host.h->submitted_block.load() == 4);
    CHECK(rig.client.node_status(ref.node_state).silent_blocks == silent);
    CHECK(rig.client.slot_status(ref.channel_slot).misses == 0);
}

// A tail whose host has no block (it died, or is late) or whose slot was
// retired: the last sample heard is crossfaded into the dry input in that
// same callback, the region is not touched, and nothing waits. In place too.
void a_tail_with_no_host_block_fades_from_the_last_sample() {
    for (int retired = 0; retired < 2; ++retired) {
        Rig rig;
        ScriptedHost host(1, {0});
        const plugin::ParamMap map = map_of({0});
        const InsertChainRef ref = rig.bind(host, 0, 0, 1, map);
        Mono m;
        m.constant(0.5f);
        for (int i = 0; i < 3; ++i) {
            rig.step(ref, m);
            host.complete(0.5f);
        }
        // Its fourth block is never completed.
        rig.step(ref, m);
        CHECK(m.out[kBlock - 1] == 0.25f);
        if (retired) rig.client.retire(ref.channel_slot);
        const uint64_t blocks = host.h->submitted_block.load();
        const InsertChainRef tail = tail_of(ref);
        const uint64_t silent = rig.client.node_status(ref.node_state).silent_blocks;
        // In place: the input plane is the output plane.
        std::vector<float> io(kBlock, 0.5f);
        const float* ip[1] = {io.data()};
        float* op[1] = {io.data()};
        rig.client.begin_callback(0);
        rig.client.process_tail(tail, ip, op, kBlock);
        rig.client.end_callback();
        for (uint32_t i = 0; i < kBlock; ++i) {
            const float t = float(i + 1) / float(kBlock);
            CHECK(std::fabs(io[i] - (0.25f * (1.f - t) + 0.5f * t)) < 1e-6f);
        }
        rig.tail(tail, m);
        CHECK(same(m.out.data(), m.in.data(), kBlock));
        CHECK(host.h->submitted_block.load() == blocks);
        CHECK(rig.client.node_status(ref.node_state).silent_blocks == silent);
    }
}

void a_plan_naming_a_reassigned_slot_reads_and_writes_nothing() {
    Rig rig;
    ScriptedHost first(1, {1}), second(1, {1});
    const plugin::ParamMap map = map_of({1});
    const InsertChainRef stale = rig.bind(first, 0, 0, 1, map);
    Mono m;
    rig.step(stale, m);
    first.complete();
    // The slot is retired and given to another host. A retired plan that
    // still names it (the bug the epoch rule exists to prevent) must see a
    // mismatch, not the new host's data.
    rig.client.retire(stale.channel_slot);
    const uint32_t again = rig.client.acquire_slot();
    CHECK(again == stale.channel_slot);
    const uint32_t gen = rig.client.assign(again, second.binding());
    CHECK(gen != stale.channel_generation);
    second.h->completed_block.store(0);
    float* out = plugin::output_plane(const_cast<void*>(static_cast<const void*>(second.h)),
                                      plugin::make_layout(1, kMaxFrames, 1), 0);
    for (uint32_t i = 0; i < kBlock; ++i) out[i] = 9.f;
    m.constant(0.75f);
    const ParamEvent ev{0, 0, 0, 3.f};
    CHECK(rig.step(stale, m, &ev, 1) == Outcome::Missed);
    for (float x : m.out) CHECK(x != 9.f);
    CHECK(second.h->submitted_block.load() == 0);
    CHECK(second.h->param_write.load() == 0 && second.h->values_seq.load() == 0);
    CHECK(second.input(0)[0] == 0.f);
    CHECK(rig.client.node_status(stale.node_state).generation_faults == 1);
    // Generation 0 is "never assigned" and never current.
    InsertChainRef zero = stale;
    zero.channel_generation = 0;
    CHECK(rig.step(zero, m) == Outcome::Missed);
}

void non_finite_output_is_a_miss_and_a_fault() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(r, m);
        host.complete();
    }
    rig.step(r, m);
    host.complete(1.f, std::numeric_limits<float>::quiet_NaN(), true);
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (float x : m.out) CHECK(std::isfinite(x));
    CHECK(m.out[0] == 0.5f * 63.f / 64.f);
    host.complete(1.f, std::numeric_limits<float>::infinity(), true);
    CHECK(rig.step(r, m) == Outcome::Missed);
    for (float x : m.out) CHECK(std::isfinite(x));
    const SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(st.nonfinite_samples == 2 && st.nonfinite_blocks == 2);
    CHECK(st.misses == 2 && st.streak == 2);
}

void parameters_are_tagged_held_and_never_early() {
    Rig rig;
    ScriptedHost host(1, {4});
    const plugin::ParamMap map = map_of({4});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map);
    Mono m;
    // First submit: the store is copied in before it (values_seq 1).
    rig.step(r, m);
    CHECK(host.h->values_seq.load() == 1);
    host.complete();
    host.replaced.clear();

    // Sent in a callback that submits: table first, ring entry tagged with
    // the block submitted in the same callback, at its offset.
    const ParamEvent a{0, 2, 40, 0.5f};
    rig.step(r, m, &a, 1);
    CHECK(host.table()[2].load() == 0.5f);
    CHECK(host.h->param_write.load() == 1);
    host.complete();
    CHECK(host.delivered.size() == 1 && host.delivered[0].block == host.h->submitted_block.load() &&
          host.delivered[0].offset == 40 && host.delivered[0].value == 0.5f);
    CHECK(host.replaced.empty());

    // The host is busy: nothing reaches the region, not the table, the
    // ring nor values_seq (rt-engineer M2, auditor L5) ...
    rig.step(r, m);  // submits; the host does not complete it
    const uint32_t seq = host.h->values_seq.load();
    const uint32_t written = host.h->param_write.load();
    const ParamEvent b{0, 1, 7, 0.25f};
    rig.step(r, m, &b, 1);
    CHECK(host.table()[1].load() == 0.f);
    CHECK(host.h->param_write.load() == written && host.h->values_seq.load() == seq);
    CHECK(rig.client.slot_status(r.channel_slot).busy_skips == 1);
    // ... and the next submit copies the store in first: the host gets the
    // value at offset 0 of the next block, late by the skip, never early.
    host.complete();
    host.replaced.clear();
    rig.step(r, m);
    CHECK(host.table()[1].load() == 0.25f);
    CHECK(host.h->values_seq.load() == seq + 1);
    host.complete();
    CHECK(host.replaced.size() == 1 && host.replaced[0].param == 1 && host.replaced[0].value == 0.25f);

    // Bypass rides in the same path.
    const ParamEvent bp{0, plugin::kBypassParam, 0, 1.f};
    rig.step(r, m, &bp, 1);
    CHECK(host.h->bypass[0].load() == 1.f);

    // An offset past the block is clamped to its last frame.
    const ParamEvent late{0, 3, 1000, 0.1f};
    host.complete();
    rig.step(r, m, &late, 1);
    host.complete();
    CHECK(!host.delivered.empty() && host.delivered.back().offset == kBlock - 1);
}

void the_first_submit_copies_wait_for_the_callback_budget() {
    ClientConfig cfg;
    Rig rig(cfg);
    // Three chains of 6000 parameters: 24 KiB of table each, against the
    // 64 KiB a callback may copy (A2.2). The third waits one callback.
    std::vector<ScriptedHost*> hosts;
    std::vector<InsertChainRef> refs;
    ScriptedHost h0(1, {6000}), h1(1, {6000}), h2(1, {6000});
    for (ScriptedHost* h : {&h0, &h1, &h2}) {
        refs.push_back(rig.bind(*h, uint32_t(refs.size()), uint32_t(refs.size()), 1, map_of({6000})));
        hosts.push_back(h);
    }
    CHECK(2 * plugin::value_copy_bytes(plugin::make_layout(1, kMaxFrames, 6000)) <= plugin::kValueCopyBudgetBytes);
    CHECK(3 * plugin::value_copy_bytes(plugin::make_layout(1, kMaxFrames, 6000)) > plugin::kValueCopyBudgetBytes);
    Mono m;
    rig.client.begin_callback(0);
    for (const InsertChainRef& r : refs) rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(h0.h->submitted_block.load() == 1 && h1.h->submitted_block.load() == 1);
    CHECK(h2.h->submitted_block.load() == 0 && h2.h->values_seq.load() == 0);
    CHECK(rig.client.slot_status(refs[2].channel_slot).budget_waits == 1);
    for (ScriptedHost* h : hosts) h->complete();
    rig.client.begin_callback(0);
    for (const InsertChainRef& r : refs) rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(h2.h->submitted_block.load() == 1 && h2.h->values_seq.load() == 1);
    // The wait was not the host's miss.
    CHECK(rig.client.slot_status(refs[2].channel_slot).misses == 0);
}

void stores_are_addressed_by_the_node_s_index() {
    Rig rig;
    ScriptedHost a(1, {2}), b(1, {2});
    const plugin::ParamMap map = map_of({2});
    const InsertChainRef ra = rig.bind(a, 3, 0, 1, map);
    const InsertChainRef rb = rig.bind(b, 5, 1, 1, map);
    Mono m;
    const ParamEvent ev{0, 1, 0, 0.9f};
    rig.client.begin_callback(0);
    rig.client.process_chain(ra, m.ip, m.op, kBlock, &ev, 1);
    rig.client.process_chain(rb, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(a.table()[1].load() == 0.9f);
    CHECK(b.table()[1].load() == 0.f);
    // A new host for chain A copies store 3 in on its first submit.
    ScriptedHost a2(1, {2});
    InsertChainRef ra2 = ra;
    ra2.channel_slot = rig.client.acquire_slot();
    ra2.channel_generation = rig.client.assign(ra2.channel_slot, a2.binding());
    rig.step(ra2, m);
    CHECK(a2.table()[1].load() == 0.9f);
    // An index past the table is counted, never followed.
    InsertChainRef wild = ra;
    wild.param_store = 1000;
    CHECK(rig.step(wild, m) == Outcome::Missed);
}

void a_callback_of_another_size_submits_nothing() {
    Rig rig;
    ScriptedHost host(1, {1});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({1}));
    Mono m;
    rig.step(r, m);
    host.complete();
    const ParamEvent ev{0, 0, 0, 0.6f};
    CHECK(rig.step(r, m, &ev, 1, 64) == Outcome::Missed);
    CHECK(host.h->submitted_block.load() == 1);
    CHECK(host.table()[0].load() == 0.f);
    CHECK(rig.client.slot_status(r.channel_slot).frame_mismatches == 1);
    // Held: the next submit copies it in.
    rig.step(r, m);
    CHECK(host.table()[0].load() == 0.6f);
}

void the_clock_ticks_only_after_a_submit() {
    Rig rig;
    alignas(64) unsigned char clock_mem[sizeof(plugin::ClockHeader)] = {};
    plugin::ClockHeader* clock = plugin::init_clock(clock_mem, 48000, kBlock, plugin::default_wake_mode());
    CHECK(clock->wake_mode == uint32_t(plugin::WakeMode::Timer));
    rig.client.attach_clock(clock);
    rig.client.begin_callback(1234);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 1234 && clock->tick.load() == 0);
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    rig.client.begin_callback(5678);
    rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 5678 && clock->tick.load() == 1);
}

// #68 RT audit N2: a period the backend could not stamp, with no earlier
// stamp to carry forward, reaches begin_callback as 0. Published, it would
// phase every timer-paced host from epoch 0. The clock keeps its last stamp.
void an_unstamped_callback_publishes_nothing() {
    Rig rig;
    alignas(64) unsigned char clock_mem[sizeof(plugin::ClockHeader)] = {};
    plugin::ClockHeader* clock = plugin::init_clock(clock_mem, 48000, kBlock, plugin::default_wake_mode());
    rig.client.attach_clock(clock);
    const uint64_t initial = clock->callback_ns.load();
    rig.client.begin_callback(0);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == initial);
    rig.client.begin_callback(9000);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 9000);
    rig.client.begin_callback(0);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 9000);
    CHECK(rig.client.callbacks() == 3);
}

// #68 review item 4: a node the session does not run this callback (a
// callback the runner does not take, a silent slot) fades its last sample
// out instead of cutting, and the next block collected ramps in, as after
// a miss. Nothing of the slot is touched and nothing is counted as the
// host's miss.
void a_node_not_run_fades_out_and_ramps_back_in() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 4; ++i) {
        rig.step(r, m);
        host.complete();
    }
    CHECK(m.out[kBlock - 1] == 0.5f);
    const SlotStatus before = rig.client.slot_status(r.channel_slot);
    const uint64_t silent_before = rig.client.node_status(r.node_state).silent_blocks;
    // Two slices of 96 and 32 frames: the fade continues across them.
    std::vector<float> a(96, 9.f), b(32, 9.f);
    float* pa[1] = {a.data()};
    float* pb[1] = {b.data()};
    rig.client.fade_node(r.node_state, pa, 1, 96);
    rig.client.fade_node(r.node_state, pb, 1, 32);
    for (uint32_t i = 0; i < 128; ++i) {
        const uint32_t k = i + 1;
        const float want = k < kFadeFrames ? 0.5f * (float(kFadeFrames - k) / float(kFadeFrames)) : 0.f;
        CHECK((i < 96 ? a[i] : b[i - 96]) == want);
    }
    const SlotStatus after = rig.client.slot_status(r.channel_slot);
    CHECK(after.misses == before.misses && after.submitted == before.submitted);
    CHECK(rig.client.node_status(r.node_state).silent_blocks == silent_before + 2);
    // A node state out of range writes silence and touches nothing.
    std::vector<float> c(16, 9.f);
    float* pc[1] = {c.data()};
    rig.client.fade_node(9999, pc, 1, 16);
    for (float x : c) CHECK(x == 0.f);
    // The next block collected comes in from 0.
    CHECK(rig.step(r, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(m.out[i] == 0.5f * (float(i) / float(kBlock)));
}

// PR #77 RT audit L5: a skip shorter than the fade, then a block collected.
// The fade got to 48/64 of the last sample; the ramp-in starts from that
// gain, not from 0, so the output does not drop to 0 in one sample.
void a_short_skip_ramps_in_from_where_the_fade_got_to() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 4; ++i) {
        rig.step(r, m);
        host.complete();
    }
    CHECK(m.out[kBlock - 1] == 0.5f);
    std::vector<float> a(16, 9.f);
    float* pa[1] = {a.data()};
    rig.client.fade_node(r.node_state, pa, 1, 16);
    const float g0 = float(kFadeFrames - 16) / float(kFadeFrames);
    CHECK(a[15] == 0.5f * g0);
    CHECK(rig.step(r, m) == Outcome::Collected);
    for (uint32_t i = 0; i < kBlock; ++i) {
        CHECK(m.out[i] == 0.5f * (g0 + (1.f - g0) * (float(i) / float(kBlock))));
    }
    CHECK(m.out[0] == a[15]);
}

// Code-reviewer M2 on PR #49: a caller that runs the plan per slice of a
// split block calls a node twice in one callback. The second call must not
// see the first's submit as a busy host (8 slices would remove the chain).
void a_second_call_in_one_callback_touches_nothing() {
    Rig rig;
    ScriptedHost host(1, {1});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({1}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(r, m);
        host.complete();
    }
    for (int cb = 0; cb < 12; ++cb) {
        rig.client.begin_callback(0);
        CHECK(rig.client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0) == Outcome::Collected);
        const ParamEvent ev{0, 0, 0, 0.3f};
        for (int slice = 0; slice < 3; ++slice) {
            std::vector<float> extra(kBlock, 9.f);
            float* ep[1] = {extra.data()};
            CHECK(rig.client.process_chain(r, m.ip, ep, kBlock, &ev, 1) == Outcome::Missed);
            for (float x : extra) CHECK(x == 0.f);
        }
        rig.client.end_callback();
        host.complete();
    }
    const SlotStatus st = rig.client.slot_status(r.channel_slot);
    CHECK(!st.removed && st.misses == 0 && st.busy_skips == 0 && st.frame_mismatches == 0);
    CHECK(host.h->submitted_block.load() == 15);
    const NodeStatus ns = rig.client.node_status(r.node_state);
    CHECK(ns.repeat_calls == 36 && ns.events_dropped == 36);
    CHECK(host.table()[0].load() == 0.f);
}

// Code-reviewer M2: an in-place node (in[c] == out[c]). The host must get
// this callback's input, not the previous output the collect wrote over it.
void an_in_place_node_submits_its_input_not_its_output() {
    Rig rig;
    ScriptedHost a(2, {0}), b(2, {0});
    const InsertChainRef ra = rig.bind(a, 0, 0, 2, map_of({0}));
    const InsertChainRef rb = rig.bind(b, 1, 1, 2, map_of({0}));
    std::vector<float> buf_l(kBlock), buf_r(kBlock), in_l(kBlock), in_r(kBlock), out_l(kBlock), out_r(kBlock);
    for (uint64_t cb = 1; cb <= 12; ++cb) {
        for (uint32_t i = 0; i < kBlock; ++i) {
            in_l[i] = buf_l[i] = float(int((cb * 131 + i) % 97) - 48) / 64.f;
            in_r[i] = buf_r[i] = -in_l[i] * 0.5f;
        }
        // Node a in place; node b with separate buffers, the reference.
        float* inplace[2] = {buf_l.data(), buf_r.data()};
        // The right plane crossed over: in[1] is out[0]'s buffer too.
        float* crossed_out[2] = {buf_r.data(), buf_l.data()};
        const float* separate_in[2] = {in_l.data(), in_r.data()};
        float* separate_out[2] = {out_l.data(), out_r.data()};
        rig.client.begin_callback(0);
        rig.client.process_chain(ra, inplace, cb % 2 ? inplace : crossed_out, kBlock, nullptr, 0);
        rig.client.process_chain(rb, separate_in, separate_out, kBlock, nullptr, 0);
        rig.client.end_callback();
        CHECK(same(a.input(0), in_l.data(), kBlock) && same(a.input(1), in_r.data(), kBlock));
        if (cb % 2) CHECK(same(buf_l.data(), out_l.data(), kBlock) && same(buf_r.data(), out_r.data(), kBlock));
        else CHECK(same(buf_r.data(), out_l.data(), kBlock) && same(buf_l.data(), out_r.data(), kBlock));
        a.complete(0.5f);
        b.complete(0.5f);
    }
}

// ADR-0012 amendment 2026-11-01: a keyed chain's region is signal + key
// channels, the key last. The node names the split; the key reaches the key
// input planes, and only the signal planes are collected. Before it, a
// keyed slot was a shape fault for a signal-only ref, and a ref counting
// the key as signal played the key's output plane and took `in[1]` as key.
void a_keyed_chain_submits_the_key_last_and_plays_only_the_signal() {
    Rig rig;
    ScriptedHost host(2, {0});  // mono signal + mono key
    InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    r.key_channels = 1;
    std::vector<float> in(kBlock), key(kBlock), out(kBlock), spare(kBlock, 3.f), prev_key(kBlock);
    const float* ip[2] = {in.data(), spare.data()};  // a stray second plane is never the key
    const float* kp[1] = {key.data()};
    float* op[2] = {out.data(), spare.data()};
    for (uint64_t cb = 1; cb <= 6; ++cb) {
        for (uint32_t i = 0; i < kBlock; ++i) {
            in[i] = float(int((cb * 37 + i) % 50) - 25) / 64.f;
            key[i] = float(int((cb * 53 + i) % 40) - 20) / 32.f;
        }
        rig.client.begin_callback(0);
        const Outcome o = rig.client.process_chain(r, ip, op, kBlock, nullptr, 0, kp);
        rig.client.end_callback();
        CHECK(same(host.input(0), in.data(), kBlock));
        CHECK(same(host.input(1), key.data(), kBlock));
        if (cb >= 3) CHECK(o == Outcome::Collected && same(out.data(), prev_key.data(), kBlock));
        for (float x : out) CHECK(x != 9.f);
        for (float x : spare) CHECK(x == 3.f);
        prev_key = key;
        host.complete_keyed(1, 9.f);
    }
    const NodeStatus ns = rig.client.node_status(r.node_state);
    CHECK(ns.shape_faults == 0);
    CHECK(rig.client.slot_status(r.channel_slot).collected == 5);

    // No key planes: the key is silence, not whatever follows `in`.
    rig.client.begin_callback(0);
    rig.client.process_chain(r, ip, op, kBlock, nullptr, 0);
    rig.client.end_callback();
    for (uint32_t i = 0; i < kBlock; ++i) CHECK(host.input(1)[i] == 0.f);
    host.complete_keyed(1, 9.f);

    // A split that is not the slot's is a shape fault: nothing submitted.
    const uint64_t before = host.h->submitted_block.load();
    InsertChainRef wrong = r;
    wrong.key_channels = 0;
    rig.client.begin_callback(0);
    CHECK(rig.client.process_chain(wrong, ip, op, kBlock, nullptr, 0, kp) == Outcome::Missed);
    rig.client.end_callback();
    CHECK(rig.client.node_status(r.node_state).shape_faults == 1);
    CHECK(host.h->submitted_block.load() == before);
}

// The key aliasing the node's output (a key bus summed into the buffer the
// node writes): the host gets this callback's key, not the output the
// collect wrote over it.
void a_key_aliasing_the_output_is_submitted_before_the_collect() {
    Rig rig;
    ScriptedHost host(2, {0});
    InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    r.key_channels = 1;
    std::vector<float> in(kBlock, 0.125f), buf(kBlock), want(kBlock);
    const float* ip[1] = {in.data()};
    const float* kp[1] = {buf.data()};
    float* op[1] = {buf.data()};
    for (uint64_t cb = 1; cb <= 6; ++cb) {
        for (uint32_t i = 0; i < kBlock; ++i) want[i] = buf[i] = float(int((cb * 71 + i) % 30) - 15) / 16.f;
        rig.client.begin_callback(0);
        rig.client.process_chain(r, ip, op, kBlock, nullptr, 0, kp);
        rig.client.end_callback();
        CHECK(same(host.input(1), want.data(), kBlock));
        CHECK(same(host.input(0), in.data(), kBlock));
        host.complete_keyed(1, 9.f);
    }
}

// PR #48's sentinel: a chain with no parameters runs with no store.
void a_chain_without_parameters_runs_with_no_store() {
    Rig rig;
    ScriptedHost host(1, {0});
    InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    r.param_store = kNoStore;
    Mono m;
    m.constant(0.25f);
    const ParamEvent ev{0, plugin::kBypassParam, 0, 1.f};
    for (int i = 0; i < 3; ++i) {
        rig.step(r, m, &ev, 1);
        host.complete();
    }
    CHECK(rig.step(r, m) == Outcome::Collected && m.out[kBlock - 1] == 0.25f);
    CHECK(host.h->bypass[0].load() == 0.f);
    CHECK(rig.client.node_status(r.node_state).events_dropped == 3);
    // A chain WITH a table cannot run on no store: a shape fault.
    ScriptedHost with(1, {2});
    InsertChainRef rw = rig.bind(with, 1, 1, 1, map_of({2}));
    rw.param_store = kNoStore;
    CHECK(rig.step(rw, m) == Outcome::Missed);
    CHECK(rig.client.node_status(rw.node_state).shape_faults == 1 && with.h->submitted_block.load() == 0);
}

// Code-reviewer L7: a swap back to a channel the node left a callback ago.
// That slot still remembers its own submit, two callbacks old: the silence
// is the swap's and must not count, which only `switched` decides here.
void a_swap_back_to_the_previous_channel_is_not_a_miss() {
    Rig rig;
    ScriptedHost a(1, {0}), b(1, {0});
    const InsertChainRef ra = rig.bind(a, 0, 0, 1, map_of({0}));
    Mono m;
    m.constant(0.5f);
    for (int i = 0; i < 3; ++i) {
        rig.step(ra, m);
        a.complete();
    }
    InsertChainRef rb = ra;
    rb.channel_slot = rig.client.acquire_slot();
    rb.channel_generation = rig.client.assign(rb.channel_slot, b.binding());
    rig.step(rb, m);
    b.complete();
    CHECK(rig.step(ra, m) == Outcome::Missed);
    CHECK(rig.client.slot_status(ra.channel_slot).misses == 0);
    a.complete();
    CHECK(rig.step(ra, m) == Outcome::Collected);
    CHECK(rig.client.slot_status(rb.channel_slot).misses == 0);
}

// Code-reviewer L5: retire() moves the generation at once, so a plan still
// naming the slot misses before the region behind it is released.
void retire_moves_the_generation() {
    Rig rig;
    ScriptedHost host(1, {0});
    const InsertChainRef r = rig.bind(host, 0, 0, 1, map_of({0}));
    Mono m;
    rig.step(r, m);
    host.complete();
    rig.client.retire(r.channel_slot);
    CHECK(rig.client.slot_status(r.channel_slot).generation != r.channel_generation);
    const uint64_t submitted = host.h->submitted_block.load();
    CHECK(rig.step(r, m) == Outcome::Missed);
    CHECK(host.h->submitted_block.load() == submitted);
    CHECK(rig.client.node_status(r.node_state).generation_faults == 1);
}

// Auditor L2: what the audio thread indexes with is clamped where it enters.
void sizes_from_the_control_thread_are_clamped() {
    ClientConfig cfg;
    cfg.max_channels = 2;
    cfg.max_stores = 1;
    cfg.max_nodes = 1;
    cfg.store_slots = 1u << 20;
    PluginClient client(cfg);
    CHECK(client.config().store_slots == plugin::kMaxParamsPerChain);
    ScriptedHost host(1, {1});
    ChannelBinding b = host.binding();
    b.map.instance_count = 99;
    const uint32_t slot = client.acquire_slot();
    InsertChainRef r;
    r.channel_slot = slot;
    r.channel_generation = client.assign(slot, b);
    r.param_store = kNoStore;
    r.node_state = 0;
    r.channels = 1;
    Mono m;
    // A table the store does not have: a shape fault, no crash.
    client.begin_callback(0);
    CHECK(client.process_chain(r, m.ip, m.op, kBlock, nullptr, 0) == Outcome::Missed);
    client.end_callback();
}

// Code-reviewer M1, auditor L3: the clock is never unmapped under a
// callback. detach_clock waits for a callback in progress to leave.
void detach_clock_waits_for_the_callback_in_progress() {
    Rig rig;
    alignas(64) unsigned char clock_mem[sizeof(plugin::ClockHeader)] = {};
    plugin::ClockHeader* clock = plugin::init_clock(clock_mem, 48000, kBlock, plugin::WakeMode::Timer);
    rig.client.attach_clock(clock);
    CHECK(rig.client.detach_clock(10));  // no callback: at once
    rig.client.attach_clock(clock);
    rig.client.begin_callback(7);
    std::atomic<int> detached{-1};
    std::thread control([&] { detached.store(rig.client.detach_clock(2000) ? 1 : 0); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(detached.load() == -1);  // still inside: it waits
    rig.client.end_callback();
    control.join();
    CHECK(detached.load() == 1);
    // After a detach the callback runs unclocked.
    rig.client.begin_callback(99);
    rig.client.end_callback();
    CHECK(clock->callback_ns.load() == 7);
    // A callback that never leaves: detach gives up and says so.
    rig.client.attach_clock(clock);
    rig.client.begin_callback(8);
    CHECK(!rig.client.detach_clock(20));
    rig.client.end_callback();
}

// Code-reviewer L4: a supervisor whose quantum is not the client's would
// fault every host on every block; it refuses before starting anything.
void the_supervisor_refuses_another_block_size() {
    ClientConfig cfg;
    cfg.max_channels = cfg.max_stores = cfg.max_nodes = 1;
    cfg.store_slots = 16;
    cfg.block_frames = 128;
    PluginClient client(cfg);
    SupervisorConfig s;
    s.host_path = "/nonexistent/sonora-plugin-host";
    s.block_frames = 256;
    HostSupervisor sup(s, client);
    CHECK(!sup.ok() && sup.why().find("block") != std::string::npos);
}

#ifdef __linux__
// Code-reviewer L3: a host that prints a valid --version line and then
// hangs is killed, reaped, and refused: the timeout is the failure.
void a_version_check_that_hangs_is_refused() {
    const std::string script = "/tmp/sonora-test-hanging-host-" + std::to_string(platform::current_process_id());
    {
        std::ofstream f(script);
        f << "#!/bin/sh\necho 'sonora-plugin-host layout " << plugin::kLayoutVersion << " clock "
          << plugin::kClockLayoutVersion << "'\nexec sleep 30\n";
    }
    ::chmod(script.c_str(), 0700);
    ClientConfig cfg;
    cfg.max_channels = cfg.max_stores = cfg.max_nodes = 1;
    cfg.store_slots = 16;
    PluginClient client(cfg);
    SupervisorConfig s;
    s.host_path = script;
    const auto t0 = std::chrono::steady_clock::now();
    {
        HostSupervisor sup(s, client);
        CHECK(!sup.ok() && sup.why().find("did not exit") != std::string::npos);
    }
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(20));
    std::remove(script.c_str());
}
#endif

}  // namespace

int main() {
    the_supervisor_refuses_another_block_size();
#ifdef __linux__
    a_version_check_that_hangs_is_refused();
#endif
    a_second_call_in_one_callback_touches_nothing();
    an_in_place_node_submits_its_input_not_its_output();
    a_chain_without_parameters_runs_with_no_store();
    a_keyed_chain_submits_the_key_last_and_plays_only_the_signal();
    a_key_aliasing_the_output_is_submitted_before_the_collect();
    a_swap_back_to_the_previous_channel_is_not_a_miss();
    an_edit_swap_bridges_from_the_old_channel_to_the_new();
    a_bridge_waits_for_the_new_host_and_never_reads_a_retired_slot();
    a_host_that_dies_in_a_bridge_stalls_nothing();
    a_removed_chain_is_played_out_into_the_dry_signal();
    a_tail_with_no_host_block_fades_from_the_last_sample();
    retire_moves_the_generation();
    sizes_from_the_control_thread_are_clamped();
    detach_clock_waits_for_the_callback_in_progress();
    blocks_are_numbered_from_one_and_collected_one_block_later();
    a_miss_fades_the_last_sample_out_and_a_late_host_costs_two();
    eight_misses_remove_the_channel();
    a_swap_fades_out_ramps_in_and_is_not_a_miss();
    a_plan_naming_a_reassigned_slot_reads_and_writes_nothing();
    non_finite_output_is_a_miss_and_a_fault();
    parameters_are_tagged_held_and_never_early();
    the_first_submit_copies_wait_for_the_callback_budget();
    stores_are_addressed_by_the_node_s_index();
    a_callback_of_another_size_submits_nothing();
    the_clock_ticks_only_after_a_submit();
    an_unstamped_callback_publishes_nothing();
    a_node_not_run_fades_out_and_ramps_back_in();
    a_short_skip_ramps_in_from_where_the_fade_got_to();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("plugin_client: ok\n");
    return 0;
}
