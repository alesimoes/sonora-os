// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scripted host and the rig test_plugin_client's files share: a real
// channel region (contracts/plugin layout 1) stepped by hand.
#pragma once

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

inline int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

using namespace sonora;
using namespace sonora::plugin_client;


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
inline InsertChainRef tail_of(const InsertChainRef& r) {
    InsertChainRef t;
    t.node_state = r.node_state;
    t.channels = r.channels;
    t.prev_slot = r.channel_slot;
    t.prev_generation = r.channel_generation;
    return t;
}

inline plugin::ParamMap map_of(std::vector<uint32_t> counts) {
    return plugin::make_param_map(counts.data(), uint32_t(counts.size()));
}

inline bool same(const float* a, const float* b, uint32_t n) { return std::memcmp(a, b, n * sizeof(float)) == 0; }
