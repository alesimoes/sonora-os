// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fake plug-in host that honours SetRenderMode (ADR-0305), in process and
// without a clock: the test calls pass() where the real host would wake. It
// speaks HostControl through the real codecs and the region through
// protocol.h, so S2 (plugins/host) and S3 (the engine's render runner) can be
// checked against one reference of the rule. Its one plug-in halves the
// input and needs `passes_per_block` passes to finish a block (a slow one);
// 0 is a plug-in that never finishes (a hang).
//
// Live mode models the deadline the real host keeps: a block still running
// after `live_budget_passes` is abandoned and the host faults. Render mode
// has no deadline: the block runs as long as it takes.
#pragma once

#include "sonora/plugin/host_control.h"
#include "sonora/plugin/protocol.h"
#include "sonora/plugin/render_mode.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::plugin::testing {

class FakeRenderHost {
public:
    enum class Exit { Running, Incompatible, Usage };

    explicit FakeRenderHost(uint32_t wire_version = control::kHostWireVersion,
                            uint32_t passes_per_block = 1, uint32_t live_budget_passes = 1)
        : wire_(wire_version), passes_per_block_(passes_per_block),
          live_budget_(live_budget_passes) {}

    // One engine message. A wire it does not speak ends it with nothing
    // sent, as host_control.h's handshake step 2 says.
    Exit receive(std::string_view msg) {
        if (exit_ != Exit::Running) return exit_;
        if (msg.empty()) return exit_ = Exit::Usage;
        const auto raw = static_cast<uint8_t>(msg[0]);
        if (!hello_ && raw == static_cast<uint8_t>(control::Type::EngineHello)) {
            uint32_t w = 0;
            if (!control::decode_wire_version(msg, w) || w != wire_) return exit_ = Exit::Incompatible;
        }
        // An old host does not know the type at all.
        if (wire_ < 6 && raw == static_cast<uint8_t>(control::Type::SetRenderMode))
            return exit_ = Exit::Usage;
        control::Type t;
        if (!control::peek_type(msg, t) || !gate_.accept(t)) return exit_ = Exit::Usage;
        std::string error;
        if (t == control::Type::EngineHello) {
            control::EngineHello h;
            if (!control::decode(msg, h, error)) return exit_ = Exit::Usage;
            hello_ = true;
            sent_hello_ = true;
        } else if (t == control::Type::SetRenderMode) {
            control::SetRenderMode m;
            if (!control::decode(msg, m, error)) return exit_ = Exit::Usage;
            render_ = m.render;
        } else if (t == control::Type::Load) {
            loaded_ = true;
        }
        return exit_;
    }

    void attach(void* region, const Layout& layout) {
        region_ = region;
        layout_ = layout;
        header().current_instance.store(-1, std::memory_order_relaxed);
        header().state.store(static_cast<uint32_t>(HostState::Ready), std::memory_order_release);
    }

    // One pass of the host's thread (protocol.h steps a to e, minus params).
    void pass() {
        ChannelHeader& h = header();
        if (static_cast<HostState>(h.state.load(std::memory_order_acquire)) != HostState::Ready) return;
        h.heartbeat.fetch_add(1, std::memory_order_relaxed);
        const uint64_t submitted = h.submitted_block.load(std::memory_order_acquire);
        if (submitted == last_) return;
        if (working_ != submitted) {
            working_ = submitted;
            spent_ = 0;
        }
        h.current_instance.store(0, std::memory_order_relaxed);
        ++spent_;
        if (passes_per_block_ == 0 || spent_ < passes_per_block_) {
            if (!render_ && spent_ >= live_budget_) {
                h.state.store(static_cast<uint32_t>(HostState::Faulted), std::memory_order_release);
            }
            return;
        }
        const uint32_t frames = h.submitted_frames.load(std::memory_order_relaxed);
        for (uint32_t c = 0; c < layout_.channels; ++c) {
            const float* in = input_plane(region_, layout_, c);
            float* out = output_plane(region_, layout_, c);
            for (uint32_t i = 0; i < frames; ++i) out[i] = in[i] * 0.5f;
        }
        h.current_instance.store(-1, std::memory_order_relaxed);
        last_ = submitted;
        h.completed_block.store(submitted, std::memory_order_release);
        h.done_word.fetch_add(1, std::memory_order_release);
    }

    bool render() const { return render_; }
    bool loaded() const { return loaded_; }
    // A host that exits at the hello has written nothing on the socket.
    bool sent_hello() const { return sent_hello_; }
    Exit exit_code() const { return exit_; }

private:
    ChannelHeader& header() { return *static_cast<ChannelHeader*>(region_); }

    uint32_t wire_;
    uint32_t passes_per_block_;
    uint32_t live_budget_;
    control::RenderModeGate gate_;
    Exit exit_ = Exit::Running;
    bool hello_ = false;
    bool sent_hello_ = false;
    bool render_ = false;
    bool loaded_ = false;
    void* region_ = nullptr;
    Layout layout_;
    uint64_t last_ = 0;
    uint64_t working_ = 0;
    uint32_t spent_ = 0;
};

}  // namespace sonora::plugin::testing
