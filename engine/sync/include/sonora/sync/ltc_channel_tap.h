// SPDX-License-Identifier: GPL-3.0-or-later
// The audio-thread half of LTC sync (ADR-0124 §7, amendment of 2026-11-15).
//
// LtcChannelTap copies one input channel of every block into the LTC input
// ring and plays the LTC output ring on one output channel. LtcTapCallback
// puts it after the engine's own callback, so the session writes every
// output first and the LTC channel's samples replace whatever the mix left
// there. Which channels are tapped is set on the control thread and read
// once per block; nothing here allocates, locks, waits or makes a system
// call.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "sonora/ltc/ltc_tap.h"
#include "sonora/process_callback.h"
#include "sonora/rt.h"

namespace sonora::sync {

class LtcChannelTap {
public:
    static constexpr int32_t kNone = -1;
    // At most this much of a stale output ring is dropped per block, so
    // switching the output off never costs one callback much.
    static constexpr std::size_t kMaxDiscardPerBlock = 4096;

    // `ring_samples` per direction. The output waits until `cushion_samples`
    // are queued before it starts to play, and again after it ran dry: the
    // generator writes once per control tick, the callback reads every
    // period, and without a cushion each tick's gap would be a dropout. When
    // it starts, anything queued past the cushion is dropped, oldest first:
    // after a stall those are positions already passed.
    LtcChannelTap(std::size_t ring_samples, std::size_t cushion_samples);

    // --- control thread ---
    // AudioBlock::inputs / outputs indexes, from 0; kNone taps nothing.
    void set_input(int32_t index) { input_.store(index, std::memory_order_release); }
    void set_output(int32_t index) { output_.store(index, std::memory_order_release); }
    int32_t input() const { return input_.load(std::memory_order_acquire); }
    int32_t output() const { return output_.load(std::memory_order_acquire); }
    ltc::LtcTap& rings() { return tap_; }
    std::size_t cushion() const { return cushion_; }
    // Blocks in which the chosen input was absent: past input_count, or a
    // null buffer. Any thread. The rings count their own overruns and
    // underruns (rings().overruns(), rings().underruns()).
    std::uint64_t missing_input() const { return missing_input_.load(std::memory_order_relaxed); }

    // --- audio thread ---
    void process(const backend::AudioBlock& block) noexcept SONORA_RT;

private:
    void tap_input(const backend::AudioBlock& block) noexcept SONORA_RT;
    void play_output(const backend::AudioBlock& block) noexcept SONORA_RT;

    ltc::LtcTap tap_;
    const std::size_t cushion_;
    std::atomic<int32_t> input_{kNone};
    std::atomic<int32_t> output_{kNone};
    std::atomic<std::uint64_t> missing_input_{0};
    // Audio thread only.
    int32_t playing_output_ = kNone;
    bool primed_ = false;
};

// The engine's callback, then the tap. The backend holds this instead of the
// session; it owns neither.
class LtcTapCallback final : public backend::ProcessCallback {
public:
    LtcTapCallback(backend::ProcessCallback& inner, LtcChannelTap& tap)
        : inner_(inner), tap_(tap) {}

    void process(const backend::AudioBlock& block) noexcept SONORA_RT override {
        inner_.process(block);
        tap_.process(block);
    }

private:
    backend::ProcessCallback& inner_;
    LtcChannelTap& tap_;
};

}  // namespace sonora::sync
