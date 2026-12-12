// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plugin_chain_runner.h"

#include <cstring>

namespace sonora {

namespace {

// Outside 1..2 in or out, or a key wider than the chain at its insert: a
// plan the builder never makes (ADR-0367 keeps every width in 1..2).
bool unsupported_shape(const PlanNode& node) noexcept {
    const uint16_t oc = node_out_channels(node);
    return node.channels == 0 || node.channels > 2 || oc < node.channels || oc > 2 || node.key_channels > 2;
}

// A chain that leaves one plane: side 1 is side 0, for a stereo reader.
void mirror_mono(const PlanNode& node, float* const out[2], std::size_t bytes) noexcept {
    if (node_out_channels(node) == 1) std::memcpy(out[1], out[0], bytes);
}

}  // namespace

void PluginChainRunner::begin(uint64_t now_ns) noexcept SONORA_RT { client_.begin_callback(now_ns); }

void PluginChainRunner::end() noexcept SONORA_RT { client_.end_callback(); }

void PluginChainRunner::skip(const PlanNode& node, float* const out[2], uint32_t frames) noexcept SONORA_RT {
    const std::size_t bytes = std::size_t(frames) * sizeof(float);
    if (node.node_state == kNoNodeState || unsupported_shape(node)) {
        // No fade state to read: silence, as run() plays for these.
        std::memset(out[0], 0, bytes);
        std::memset(out[1], 0, bytes);
        return;
    }
    client_.fade_node(node.node_state, out, node_out_channels(node), frames);
    mirror_mono(node, out, bytes);
}

void PluginChainRunner::tail(const PlanNode& node, const float* const in[2], float* const out[2],
                             uint32_t frames) noexcept SONORA_RT {
    const std::size_t bytes = std::size_t(frames) * sizeof(float);
    if (node.node_state == kNoNodeState || unsupported_shape(node)) {
        if (in[0] != out[0]) std::memmove(out[0], in[0], bytes);
        if (in[1] != out[1]) std::memmove(out[1], in[1], bytes);
        return;
    }
    plugin_client::InsertChainRef ref{plugin_client::kNoSlot, 0, plugin_client::kNoStore, node.node_state,
                                      node.channels, 0};
    ref.prev_slot = node.prev_channel_slot;
    ref.prev_generation = node.prev_channel_generation;
    ref.out_channels = node.out_channels;
    client_.process_tail(ref, in, out, frames);
    mirror_mono(node, out, bytes);
}

void PluginChainRunner::run(const PlanNode& node, const float* const in[2], float* const out[2],
                            uint32_t frames, const ChainParamEvent* events,
                            uint32_t event_count) noexcept SONORA_RT {
    run_keyed(node, in, nullptr, out, frames, events, event_count);
}

void PluginChainRunner::run_keyed(const PlanNode& node, const float* const in[2], const float* const* key,
                                  float* const out[2], uint32_t frames, const ChainParamEvent* events,
                                  uint32_t event_count) noexcept SONORA_RT {
    const std::size_t bytes = std::size_t(frames) * sizeof(float);
    if (node.channel_slot == kSilentChannelSlot) {
        // The session never runs one; a caller that does gets its fade.
        skip(node, out, frames);
        if (event_count) events_dropped_.store(events_dropped() + event_count, std::memory_order_relaxed);
        return;
    }
    if (node.node_state == kNoNodeState) {
        std::memset(out[0], 0, bytes);
        std::memset(out[1], 0, bytes);
        bump(no_node_state_);
        if (event_count) events_dropped_.store(events_dropped() + event_count, std::memory_order_relaxed);
        return;
    }
    if (unsupported_shape(node)) {
        std::memset(out[0], 0, bytes);
        std::memset(out[1], 0, bytes);
        bump(unsupported_);
        if (event_count) events_dropped_.store(events_dropped() + event_count, std::memory_order_relaxed);
        return;
    }
    plugin_client::InsertChainRef ref{node.channel_slot, node.channel_generation, node.param_store,
                                      node.node_state, node.channels, node.key_channels};
    ref.prev_slot = node.prev_channel_slot;
    ref.prev_generation = node.prev_channel_generation;
    ref.out_channels = node.out_channels;
    const plugin_client::Outcome o =
        client_.process_chain(ref, in, out, frames, event_count ? events : nullptr, event_count, key);
    mirror_mono(node, out, bytes);
    switch (o) {
        case plugin_client::Outcome::Collected: bump(collected_); break;
        case plugin_client::Outcome::Missed: bump(missed_); break;
        case plugin_client::Outcome::Removed: bump(removed_); break;
    }
}

}  // namespace sonora
