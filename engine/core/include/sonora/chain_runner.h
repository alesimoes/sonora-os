// SPDX-License-Identifier: GPL-3.0-or-later
//
// What an InsertChain node runs on the audio thread (ADR-0012 §7.2).
//
// The seam the session's chains go through: the live engine installs
// PluginChainRunner; the offline bounce (ADR-0305) is to install a render
// runner through the same interface, so Session::process, the plan and its
// PDC are shared and only the runner differs.
//
// PluginChainRunner (plugin_chain_runner.h) implements it over
// engine/plugin_client's PluginClient, in engine/core because ADR-0007 draws
// the edge core -> plugin_client and not the reverse; the core still links
// no plugin SDK and starts no host. engine/core's tests
// implement it as a channel that delays by its declared latency, which is
// how the 2048-sample alignment is checked before any host exists. A node
// bound to no channel slot (laid out with latency 0) passes the chain's
// input through. A bound node the session does not run (no runner
// installed, or a callback the runner does not take) plays silence,
// counted in Session::unrun_chain_blocks(): the plan delays every other
// path by its latency, so its dry input would be early.
//
// The session's call sequence, once per callback, only when the plan has an
// InsertChain node:
//
//     begin(now_ns);
//     run(node, in, out, nframes);   // each InsertChain node, plan order
//     end();                         // right after plan.last_insert_node
//
// run() sees the whole callback, frames == nframes, once per node: the
// depth-1 protocol submits one block per callback. A callback longer than
// PlaybackConfig::max_block_frames is mixed in pieces, so the session calls
// none of the three for it; its bound chains play silence, and
// Session::chain_bypassed_blocks() counts it. A zero-frame callback calls
// none of the three and is not counted: it has nothing to mix, so end()
// would never come.
//
// PluginChainRunner, the adapter over engine/plugin_client (PR #49), is direct:
//   begin(now_ns)  -> PluginClient::begin_callback(now_ns)
//   run(node, ...) -> PluginClient::process_chain({node.channel_slot,
//                     node.channel_generation, node.param_store,
//                     node.node_state, node.channels}, in, out, frames,
//                     events, count)
// The events are the parameter changes the control thread posted for the
// node's param_store since the last callback (Session::post_plugin_param;
// ADR-0012 §5.1: the audio thread is the parameter ring's only producer),
// in the order they were posted, followed by the values of the node's plan
// plugin lanes (ADR-0027 §5) that this callback sends: after the posted
// changes, so an automated parameter ends on its lane, not its knob. Each
// is at offset 0.
//   end()          -> PluginClient::end_callback()
// and engine/control's ChainResolver fills ChainBinding::latency_frames from
// PluginClient::latency_frames(slot), with the slot, generation, store and
// node state the supervisor assigned. kNoChannelSlot is plugin_client's
// kNoSlot and kNoParamStore its kNoStore (both 0xFFFFFFFF). InsertChainRef
// has no "none" for node_state: every bound chain needs a valid one, so the
// resolver assigns it per chain stable id, as a delay line is kept.
// "Unbound" is decided by the builder, not the runner: layout_track_graph()
// lays out a binding with no slot or no node state as kNoChannelSlot with
// latency 0, and the session passes it through, aligned. A node that still
// reaches run() at kNoNodeState comes from a plan the builder did not make;
// its planned latency cannot be honoured, so the adapter plays silence,
// counted, never the dry input (which would arrive that latency early) and
// never process_chain.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "sonora/playback_plan.h"
#include "sonora/plugin_client/plugin_client.h"
#include "sonora/rt.h"

namespace sonora {

// A parameter change for one chain: dense index (or kBypassParam) and
// format-native value, as plugin_client takes it, so the session's array
// reaches process_chain without a copy.
using ChainParamEvent = plugin_client::ParamEvent;

class ChainRunner {
public:
    // Before the callback's first InsertChain node. `now_ns` is
    // CLOCK_MONOTONIC (std::chrono::steady_clock) at the period's start, as
    // the backend stamped it (AudioBlock::callback_ns); the session reads
    // no clock.
    virtual void begin(uint64_t now_ns) noexcept SONORA_RT = 0;
    // `in` and `out` are the node's input and its scratch buffer, both
    // stereo planes; a mono chain (node.channels == 1) reads and writes
    // side 0 only. Must not wait: a host that is not done is a miss,
    // played as the implementation's silence. `events`: this callback's
    // parameter changes for node.param_store, posted changes then plan lane
    // values, `event_count` of them (0 with `events` null when there are
    // none).
    virtual void run(const PlanNode& node, const float* const in[2], float* const out[2],
                     uint32_t frames, const ChainParamEvent* events,
                     uint32_t event_count) noexcept SONORA_RT = 0;
    // run() for a node with node.key_channels (ADR-0058): `key` has that
    // many planes of `frames`, the side-chain input, read and never played;
    // null is a silent key. A runner with no key input runs the chain on
    // its signal alone, which only a test's runner is.
    virtual void run_keyed(const PlanNode& node, const float* const in[2], const float* const* key,
                           float* const out[2], uint32_t frames, const ChainParamEvent* events,
                           uint32_t event_count) noexcept SONORA_RT {
        (void)key;
        run(node, in, out, frames, events, event_count);
    }
    // After the last InsertChain node (§7.2 step 3: the hosts' tick).
    virtual void end() noexcept SONORA_RT = 0;
    // A bound node the session does not run this callback, or this slice
    // of it: a callback the runner does not take, or a chain laid out at
    // kSilentChannelSlot. `out` gets silence, faded from the node's last
    // sample rather than cut, so the next block run ramps back in (#68
    // review item 4). Outside begin/end, possibly more than once per
    // callback (slices). Nothing of a host is touched.
    virtual void skip(const PlanNode& node, float* const out[2], uint32_t frames) noexcept SONORA_RT = 0;
    // A node bound to no channel that names the one its chain had
    // (node.prev_channel_slot, with channel_slot kNoChannelSlot): the last
    // insert was removed and the host that ran the chain still lives. The
    // runner plays that host out into `in`, the dry signal, so the removal
    // is not a cut. Between begin() and end(), once per callback. A runner
    // with no host to play out passes the input through.
    virtual void tail(const PlanNode& node, const float* const in[2], float* const out[2],
                      uint32_t frames) noexcept SONORA_RT {
        (void)node;
        const std::size_t bytes = std::size_t(frames) * sizeof(float);
        if (in[0] != out[0]) std::memmove(out[0], in[0], bytes);
        if (in[1] != out[1]) std::memmove(out[1], in[1], bytes);
    }
    // The one callback size this runner takes, or 0 for any up to
    // PlaybackConfig::max_block_frames. A callback of another size calls
    // none of begin, run and end: its bound chains play silence, counted in
    // Session::chain_bypassed_blocks(). PluginChainRunner's is the client's
    // block_frames, which contracts/plugin requires of every block.
    virtual uint32_t block_frames() const noexcept SONORA_RT = 0;

protected:
    // Not owned by the session; never deleted through this type.
    ~ChainRunner() = default;
};

}  // namespace sonora
