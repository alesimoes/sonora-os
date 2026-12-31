// SPDX-License-Identifier: GPL-3.0-or-later
//
// The balance tap (ADR-0419 §1): the post-fader stereo signal of up to 32
// strips at once, sample aligned, for the Reference view's spectra. Slot 0 is
// the Master, always; slots 1 to 31 are the strips the control thread posts.
//
// Threads. The control thread enables the tap and posts a slot table, which
// the audio thread takes up at a callback's start. During a mix each strip's
// node copies its output into its slot's staging, on whichever graph worker
// runs it; after the mix the audio thread alone pushes the slots into the
// ring as one chunk, whole or not at all, so the ring has one producer. A
// chunk that does not fit is counted and lost, never waited for. One reader
// drains it (engine/control BalanceAnalyser). No FFT here.
//
// A graph worker abandoned at its deadline may still be copying callbacks
// later (graph_session.cpp). So a slot is held through a flag nobody waits
// on, and says which mix filled it: a slot that is held, or was filled by
// another mix, is silence in this one's chunk.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "sonora/monitor_tap.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora {

struct BalanceStrip {
    TapSource kind = TapSource::Off;   // Bus or Track
    uint32_t index = 0;                // the engine's, as MonitorTap's
};

class BalanceTap {
public:
    static constexpr uint32_t kSlots = 32;
    static constexpr double kRingSeconds = 0.5;

    // Ahead of each chunk's samples: the slots' planes, left then right,
    // slot 0 first, `frames` samples each.
    struct Chunk {
        uint32_t frames = 0;
        uint32_t slots = 0;
        uint32_t table = 0;   // the posted table it was taken under; 0: none yet
        // 1: it does not follow the chunk before it (the start of a roll, a
        // chunk lost between them).
        uint32_t breaks = 0;
    };

    BalanceTap() = default;
    BalanceTap(const BalanceTap&) = delete;
    BalanceTap& operator=(const BalanceTap&) = delete;

    // At session construction: staging, tables and ring. Allocates.
    void prepare(uint32_t sample_rate, uint32_t max_frames, uint32_t tracks, uint32_t buses);

    // --- control thread ---
    void set_enabled(bool on) noexcept { enabled_.store(on, std::memory_order_relaxed); }
    bool enabled() const noexcept { return enabled_.load(std::memory_order_relaxed); }
    // Slots 1 to `count` become `strips`, at the next callback. False,
    // posting nothing, while the table before it waits to be taken up (try
    // again), for more strips than slots, or for one the session has not.
    bool post(const BalanceStrip* strips, uint32_t count, uint32_t table) noexcept;

    // --- audio thread ---
    // Once per callback, before its first mix. `measure`: the transport rolls,
    // records nothing and nothing is soloed.
    void begin_block(bool measure) noexcept SONORA_RT;
    // At each strip's post-fader meter, on a graph worker too. `stamp`: the
    // mix() the node belongs to.
    void feed(TapSource kind, uint32_t index, const float* const* lr, uint32_t frames,
              uint64_t stamp) noexcept SONORA_RT {
        if (active_.load(std::memory_order_relaxed)) stage(kind, index, lr, frames, stamp);
    }
    // After mix() `stamp`, `frames` long: its chunk.
    void end_mix(uint32_t frames, uint64_t stamp) noexcept SONORA_RT {
        if (active_.load(std::memory_order_relaxed)) push(frames, stamp);
    }

    // --- the reader (one thread) ---
    // The next chunk and its samples; false when no whole chunk is there yet.
    // `samples` holds at least max_chunk_samples().
    bool read(Chunk& chunk, float* samples) noexcept;
    std::size_t max_chunk_samples() const noexcept {
        return std::size_t{kSlots} * 2 * max_frames_;
    }

    // --- any thread ---
    uint64_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }

private:
    struct Slot {
        std::atomic<bool> held{false};
        std::atomic<uint64_t> filled{0};   // the mix() whose samples it holds; 0: none
    };
    static constexpr std::size_t kHeader = sizeof(Chunk) / sizeof(float);
    static_assert(sizeof(Chunk) % sizeof(float) == 0, "a chunk's header is whole ring items");

    float* staged(uint32_t slot, uint32_t side) const noexcept {
        return staging_.get() + (std::size_t{slot} * 2 + side) * max_frames_;
    }
    // The slot table's entry for a strip; null when it cannot have one.
    std::atomic<uint8_t>* entry(TapSource kind, uint32_t index) const noexcept SONORA_RT;
    void adopt() noexcept SONORA_RT;
    void stage(TapSource kind, uint32_t index, const float* const* lr, uint32_t frames,
               uint64_t stamp) noexcept SONORA_RT;
    void push(uint32_t frames, uint64_t stamp) noexcept SONORA_RT;

    uint32_t max_frames_ = 0;
    uint32_t tracks_ = 0;
    uint32_t buses_ = 0;
    std::unique_ptr<float[]> staging_;   // kSlots x 2 x max_frames_
    std::unique_ptr<float[]> silence_;   // max_frames_
    std::unique_ptr<RingBuffer<float>> ring_;
    std::array<Slot, kSlots> slots_;
    // Per engine track, then per bus: the strip's slot, 0 for none. Written
    // by the audio thread at adoption; a late worker may read it meanwhile.
    std::unique_ptr<std::atomic<uint8_t>[]> slot_of_;

    // The handshake: the control thread writes the posted table only while
    // `posted_` is false, the audio thread reads it only while it is true.
    std::atomic<bool> posted_{false};
    std::array<BalanceStrip, kSlots> next_{};
    uint32_t next_count_ = 0;
    uint32_t next_table_ = 0;

    // Audio thread only.
    std::array<BalanceStrip, kSlots> current_{};
    uint32_t used_ = 1;
    uint32_t table_ = 0;
    bool breaks_ = true;

    // The reader's: a header read whose samples were not all there yet.
    Chunk pending_;
    bool has_pending_ = false;

    std::atomic<bool> enabled_{false};
    // Written by the audio thread at a callback's start; read by the workers.
    std::atomic<bool> active_{false};
    std::atomic<uint64_t> dropped_{0};
};

}  // namespace sonora
