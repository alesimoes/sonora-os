// SPDX-License-Identifier: GPL-3.0-or-later
//
// The per-device delays of a DeviceAlignment, applied on the audio thread
// (ADR-0289 §3, §7): the session's inputs before anything reads them, its
// outputs after everything wrote them, so monitoring, recording, playback
// and the ADR-0060 output paths all carry the same alignment.
//
// Every line is sized at construction for `max_delay` frames behind a
// `max_block` block; inputs() and outputs() allocate, lock and log nothing.
// A changed delay takes effect at the next block, crossfaded from the old
// read position to the new one over kFadeFrames, so a latency change clicks
// no more than an edge ramp does (plan 0.3: applied at a period boundary).
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/process_callback.h"
#include "sonora/device_alignment.h"
#include "sonora/rt.h"

namespace sonora {

class DevicePad {
public:
    static constexpr uint32_t kFadeFrames = 64;

    // Device spans in an alignment must not overlap: a channel in two would
    // be delayed twice. align_devices() takes them from DeviceSet's own
    // layout, Interface 1's channels first.
    // `inputs`/`outputs`: the channels it can pad; a device span past them
    // is left unpadded and counted. 0 `max_delay`: a pass-through.
    DevicePad(uint32_t inputs, uint32_t outputs, uint32_t max_delay, uint32_t max_block);

    // The block with each input channel of a device that needs it replaced
    // by its delayed copy, in the pad's own buffers; the rest point where
    // `raw` did. A block over max_block, or a single device, passes through.
    backend::AudioBlock inputs(const backend::AudioBlock& raw, const DeviceAlignment& a) noexcept SONORA_RT;
    // Delays each output channel of a device in place.
    void outputs(const backend::AudioBlock& block, const DeviceAlignment& a) noexcept SONORA_RT;

    uint32_t max_delay() const noexcept { return max_delay_; }
    // Blocks a channel was not padded in although its device needed it.
    uint64_t unpadded() const noexcept { return unpadded_; }

private:
    struct Line {
        uint32_t pos = 0;
        uint32_t delay = 0;
        bool warm = false;   // history is the signal's, not stale
    };

    // x into line `l`'s history, `d` frames late into y; x may equal y.
    void run(uint32_t l, const float* x, float* y, uint32_t frames, uint32_t d) noexcept SONORA_RT;
    float* history(uint32_t l) noexcept { return history_.get() + static_cast<std::size_t>(l) * cap_; }

    uint32_t in_channels_;
    uint32_t out_channels_;
    uint32_t max_delay_;
    uint32_t max_block_;
    uint32_t cap_;
    std::unique_ptr<float[]> history_;   // (in + out) lines x cap_
    std::unique_ptr<Line[]> lines_;
    std::unique_ptr<float[]> in_buf_;    // in_channels_ x max_block_
    std::unique_ptr<const float*[]> in_ptrs_;
    uint64_t unpadded_ = 0;
};

}  // namespace sonora
