// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/platform/process.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/render_chain_runner.h"

#include <cstring>
#include <utility>

#include "sonora/platform/wake.h"

namespace sonora {

namespace {

void silence(float* const out[2], uint32_t frames) noexcept SONORA_RT {
    std::memset(out[0], 0, std::size_t(frames) * sizeof(float));
    std::memset(out[1], 0, std::size_t(frames) * sizeof(float));
}

}  // namespace

RenderChainRunner::RenderChainRunner(std::vector<RenderHost*> hosts, uint32_t block_frames)
    : block_frames_(block_frames) {
    slots_.resize(hosts.size());
    for (std::size_t i = 0; i < hosts.size(); ++i) {
        slots_[i].host = hosts[i];
        slots_[i].eng = plugin::make_engine_channel(block_frames);
        // The table was seeded from the document before the host started
        // (ChainSpec::values), and only this runner writes it after: there
        // is no private store to copy in, so no resync.
        slots_[i].eng.resync = false;
    }
}

void RenderChainRunner::begin(uint64_t) noexcept SONORA_RT {}

void RenderChainRunner::end() noexcept SONORA_RT {}

void RenderChainRunner::skip(const PlanNode&, float* const out[2], uint32_t frames) noexcept SONORA_RT {
    silence(out, frames);
}

void RenderChainRunner::run(const PlanNode& node, const float* const in[2], float* const out[2],
                            uint32_t frames, const ChainParamEvent* events,
                            uint32_t event_count) noexcept SONORA_RT {
    process(node, in, nullptr, out, frames, events, event_count);
}

void RenderChainRunner::run_keyed(const PlanNode& node, const float* const in[2], const float* const* key,
                                  float* const out[2], uint32_t frames, const ChainParamEvent* events,
                                  uint32_t event_count) noexcept SONORA_RT {
    process(node, in, key, out, frames, events, event_count);
}

void RenderChainRunner::fail(Fault f, uint32_t slot) noexcept SONORA_RT {
    if (failure_.fault != Fault::None) return;
    failure_.fault = f;
    failure_.slot = slot;
}

void RenderChainRunner::process(const PlanNode& node, const float* const in[2], const float* const* key,
                                float* const out[2], uint32_t frames, const ChainParamEvent* events,
                                uint32_t event_count) noexcept SONORA_RT {
    if (failed()) {
        silence(out, frames);
        return;
    }
    const uint32_t s = node.channel_slot;
    // ADR-0367: a widened chain leaves two planes from one.
    const uint32_t oc = node_out_channels(node);
    if (s >= slots_.size() || node.channel_generation != kRenderGeneration || node.channels == 0 ||
        node.channels > 2 || oc < node.channels || oc > 2 || node.key_channels > 2 || frames != block_frames_) {
        fail(Fault::Shape, s < slots_.size() ? s : 0);
        silence(out, frames);
        return;
    }
    Slot& slot = slots_[s];
    RenderHost& host = *slot.host;
    plugin::ChannelHeader& h = host.header();
    const plugin::Layout& layout = host.layout();
    const uint32_t planes = uint32_t(node.channels) + node.key_channels;
    if (layout.channels != planes || layout.out_channels < oc || frames > layout.max_frames) {
        fail(Fault::Shape, s);
        silence(out, frames);
        return;
    }
    if (!plugin::channel_idle(h, slot.eng)) {
        fail(Fault::NotIdle, s);
        silence(out, frames);
        return;
    }
    void* region = host.region();
    // This block's input goes in before last block's output comes out:
    // `in` may be `out` (an in-place node), and the host is idle, so its
    // planes are ours until the submit.
    for (uint32_t c = 0; c < planes; ++c) {
        const float* src = c < node.channels ? in[c] : (key != nullptr ? key[c - node.channels] : nullptr);
        float* dst = plugin::input_plane(region, layout, c);
        if (src != nullptr) std::memcpy(dst, src, std::size_t(frames) * sizeof(float));
        else std::memset(dst, 0, std::size_t(frames) * sizeof(float));
    }
    if (slot.eng.block == 0) {
        silence(out, frames);   // nothing submitted yet: the pipeline's first block
    } else {
        for (uint32_t c = 0; c < oc; ++c)
            nonfinite_ += plugin::collect_output(out[c], plugin::output_plane(region, layout, c), frames);
    }
    if (oc == 1) std::memcpy(out[1], out[0], std::size_t(frames) * sizeof(float));

    const uint64_t tag = plugin::next_block(slot.eng);
    std::atomic<float>* table = plugin::value_table(region, layout);
    for (uint32_t i = 0; i < event_count; ++i) {
        const ChainParamEvent& e = events[i];
        // A full ring is not a loss: send_param wrote the table and bumped
        // values_seq, so the host re-reads it for this block.
        const plugin::ParamChange p{tag, e.instance, e.param, e.offset < frames ? e.offset : frames - 1, e.value};
        (void)plugin::send_param(h, slot.eng, table, host.map(), p);
    }
    plugin::submit_block(h, slot.eng, frames);
    ++submitted_;
    if (plugin::ClockHeader* clock = host.clock()) {
        plugin::publish_tick(*clock);
        platform::wake_all(clock->tick);
    }
}

bool RenderChainRunner::await_all(RenderTiming& timing) {
    for (uint32_t s = 0; s < slots_.size() && !failed(); ++s) {
        if (!await_one(s, timing)) return false;
    }
    return !failed();
}

bool RenderChainRunner::await_one(uint32_t s, RenderTiming& timing) {
    Slot& slot = slots_[s];
    plugin::ChannelHeader& h = slot.host->header();
    const uint32_t count = h.instance_count;
    const uint64_t start = timing.now_ns();
    for (;;) {
        // done_word before the look, so a completion in between ends the sleep.
        const uint32_t seen = h.done_word.load(std::memory_order_acquire);
        if (plugin::channel_idle(h, slot.eng)) return true;
        const plugin::HostState state = plugin::checked_state(h.state.load(std::memory_order_acquire));
        if (state != plugin::HostState::Ready) {
            fail(Fault::Faulted, s);
            const int32_t refused = plugin::checked_instance(h.refusal_instance.load(std::memory_order_relaxed), count);
            failure_.instance = refused >= 0 ? refused
                                             : plugin::checked_instance(h.current_instance.load(std::memory_order_relaxed), count);
            return false;
        }
        const uint64_t waited = timing.now_ns() - start;
        if (waited < kSpinNs) continue;
        if (!slot.host->running()) {
            fail(Fault::Exited, s);
            failure_.instance = plugin::checked_instance(h.current_instance.load(std::memory_order_relaxed), count);
            failure_.detail = slot.host->exit_text();
            return false;
        }
        if (waited >= kBlockTimeoutNs) {
            fail(Fault::Timeout, s);
            failure_.instance = plugin::checked_instance(h.current_instance.load(std::memory_order_relaxed), count);
            return false;
        }
        const uint64_t left = kBlockTimeoutNs - waited;
        timing.wait_change(h.done_word, seen, left < kSliceNs ? left : kSliceNs);
    }
}

}  // namespace sonora
