// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ChainRunner the engine installs: each InsertChain node runs
// through engine/plugin_client's PluginClient, so a plan's chains reach the
// out-of-process hosts (ADR-0012 §7.2, checklist 4).
//
// Here, in engine/core, rather than in engine/plugin_client as
// insert_chain_runner.h first sketched it: ADR-0007's dependency graph
// draws engine/core -> engine/plugin_client and not the reverse, and the
// adapter needs both PlanNode and PluginClient. The core still links no
// plugin SDK and starts no process; it calls the RT half's three entry
// points and nothing else of plugin_client on the audio thread.
//
// Per node:
//   - node_state == kNoNodeState: silence, counted, never handed to the
//     client. layout_track_graph() lays such a binding out unbound (no
//     slot, latency 0), so the session passes it through aligned and never
//     calls this for it; reaching here means a plan not made by the
//     builder, whose latency was planned for a host that cannot run.
//     Playing it dry would put the track on the bus that latency early.
//   - channels outside 1..2, in or out: silence, counted. A chain's input
//     is its track's width (§7.1) and its output that or, widened by an
//     insert of a mono track, 2 (ADR-0367); anything else is a
//     ChannelMismatch refused at validation, a plan the builder never
//     makes. The session's scratch buffers are stereo planes;
//     PluginClient would index planes the caller lacks.
//   - otherwise process_chain with the whole callback. A chain that leaves
//     one plane writes side 0 and side 1 is set to it; a widened one
//     (node_out_channels() 2) writes both, which the fader reads through
//     PlanTrack::out_channels. Copying side 0 is a cheap defence against a
//     plan whose track width disagrees with the node's: a stereo fader
//     would otherwise read a previous node's samples from side 1.
// Parameter events are handed on as the session gathered them for the
// node's store (Session::post_plugin_param). A node the runner does not hand
// to the client (no node state, too wide) drops them, counted in
// events_dropped().
#pragma once

#include <atomic>
#include <cstdint>

#include "sonora/chain_runner.h"
#include "sonora/plugin_client/plugin_client.h"

namespace sonora {

static_assert(kNoChannelSlot == plugin_client::kNoSlot,
              "a plan's unbound chain is plugin_client's free slot value");
static_assert(kNoParamStore == plugin_client::kNoStore,
              "a plan's chain without a store is plugin_client's kNoStore");

class PluginChainRunner final : public ChainRunner {
public:
    // `client` outlives the runner, and the runner every callback that can
    // have loaded it (Session::set_insert_chains).
    explicit PluginChainRunner(plugin_client::PluginClient& client) : client_(client) {}

    void begin(uint64_t now_ns) noexcept SONORA_RT override;
    void run(const PlanNode& node, const float* const in[2], float* const out[2], uint32_t frames,
             const ChainParamEvent* events, uint32_t event_count) noexcept SONORA_RT override;
    // The key goes to process_chain(), which submits it into the region's
    // last planes; the slot's layout must carry node.key_channels, or the
    // client counts a shape fault and the chain plays silence.
    void run_keyed(const PlanNode& node, const float* const in[2], const float* const* key,
                   float* const out[2], uint32_t frames, const ChainParamEvent* events,
                   uint32_t event_count) noexcept SONORA_RT override;
    void tail(const PlanNode& node, const float* const in[2], float* const out[2],
              uint32_t frames) noexcept SONORA_RT override;
    void end() noexcept SONORA_RT override;
    void skip(const PlanNode& node, float* const out[2],
              uint32_t frames) noexcept SONORA_RT override;
    uint32_t block_frames() const noexcept SONORA_RT override {
        return client_.config().block_frames;
    }

    // Counters for the control thread, monotonic. One per node run.
    uint64_t collected() const { return collected_.load(std::memory_order_relaxed); }
    uint64_t missed() const { return missed_.load(std::memory_order_relaxed); }
    uint64_t removed() const { return removed_.load(std::memory_order_relaxed); }
    uint64_t no_node_state() const { return no_node_state_.load(std::memory_order_relaxed); }
    uint64_t unsupported() const { return unsupported_.load(std::memory_order_relaxed); }
    // Parameter events of nodes not handed to the client, one per event.
    uint64_t events_dropped() const { return events_dropped_.load(std::memory_order_relaxed); }

private:
    // One writer, the audio thread: load and store, no read-modify-write.
    static void bump(std::atomic<uint64_t>& c) noexcept SONORA_RT {
        c.store(c.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }

    plugin_client::PluginClient& client_;
    std::atomic<uint64_t> collected_{0};
    std::atomic<uint64_t> missed_{0};
    std::atomic<uint64_t> removed_{0};
    std::atomic<uint64_t> no_node_state_{0};
    std::atomic<uint64_t> unsupported_{0};
    std::atomic<uint64_t> events_dropped_{0};
};

}  // namespace sonora
