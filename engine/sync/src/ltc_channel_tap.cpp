// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/sync/ltc_channel_tap.h"

#include <cstring>

namespace sonora::sync {

LtcChannelTap::LtcChannelTap(std::size_t ring_samples, std::size_t cushion_samples)
    : tap_(ring_samples), cushion_(cushion_samples) {}

void LtcChannelTap::process(const backend::AudioBlock& block) noexcept SONORA_RT {
    tap_input(block);
    play_output(block);
}

void LtcChannelTap::tap_input(const backend::AudioBlock& block) noexcept SONORA_RT {
    const int32_t in = input_.load(std::memory_order_acquire);
    if (in == kNone) return;
    const auto index = static_cast<uint32_t>(in);
    if (index >= block.input_count || block.inputs == nullptr || block.inputs[index] == nullptr) {
        missing_input_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    tap_.push_input(block.inputs[index], block.nframes);
}

void LtcChannelTap::play_output(const backend::AudioBlock& block) noexcept SONORA_RT {
    const int32_t out = output_.load(std::memory_order_acquire);
    if (out != playing_output_) {
        playing_output_ = out;
        primed_ = false;
    }
    if (out == kNone) {
        // What the generator wrote before it was switched off would play,
        // stale, at the start of the next run.
        tap_.discard_output(kMaxDiscardPerBlock);
        return;
    }
    const auto index = static_cast<uint32_t>(out);
    if (index >= block.output_count || block.outputs == nullptr || block.outputs[index] == nullptr) {
        return;
    }
    float* dst = block.outputs[index];
    if (!primed_) {
        const std::size_t want = cushion_ + block.nframes;
        const std::size_t queued = tap_.output_queued();
        if (queued < want) {
            std::memset(dst, 0, block.nframes * sizeof(float));
            return;
        }
        // More than the cushion: the generator wrote positions this output
        // already passed in silence (a control-thread stall ran the ring
        // dry). Played now they would put the LTC behind the session for
        // good, so the oldest go, in bounded steps, until only the cushion
        // is left (review of #855).
        if (queued > want) {
            const std::size_t excess = queued - want;
            tap_.discard_output(excess < kMaxDiscardPerBlock ? excess : kMaxDiscardPerBlock);
            if (excess > kMaxDiscardPerBlock) {
                std::memset(dst, 0, block.nframes * sizeof(float));
                return;
            }
        }
        primed_ = true;
    }
    // Ran dry (the transport stopped, or the control thread fell behind):
    // silence until a fresh cushion is queued, rather than a stutter.
    if (tap_.pull_output(dst, block.nframes) < block.nframes) primed_ = false;
}

}  // namespace sonora::sync
