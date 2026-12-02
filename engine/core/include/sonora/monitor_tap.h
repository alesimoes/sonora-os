// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor tap (ADR-0354 §1, §4): one extra loudness and stereo
// meter, and a decimated scope ring, on one strip's post-fader signal at a
// time. Session holds one, sized at construction; off by default.
//
// Threads. The control thread selects a source (select / select_checked)
// and asks for a reset; both are single atomic stores. The audio thread
// latches the selection once per callback in begin_block(), before any node
// runs, so every node of one callback (on any graph worker) compares against
// the same source, and only the one strip that matches calls into the
// meter and the ring. The publisher thread reads the meter's atomics, the
// generation and the ring (copy_pairs) and never blocks the audio thread:
// the ring overwrites (sonora/pair_ring.h).
//
// Strips are named by engine index: a track by engine track, a bus by engine
// bus (the document's display order), the Master by 0. A strip being
// removed is the control thread's to switch off first (engine/control
// follow_monitor_tap); the tap holds no pointer into strip buffers, so a
// stale index only ever compares unequal or measures silence.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "sonora/dsp/meter.h"
#include "sonora/rt.h"

namespace sonora {

// The same numbering as api::MonitorSourceKind; engine/control asserts it.
enum class TapSource : uint32_t { Off = 0, Master = 1, Bus = 2, Track = 3 };

class MonitorTap {
public:
    static constexpr std::size_t kRingPairs = 8192;
    static constexpr uint32_t kTargetRate = 12000;

    MonitorTap() = default;
    MonitorTap(const MonitorTap&) = delete;
    MonitorTap& operator=(const MonitorTap&) = delete;

    // At session construction: the meter's state and the ring. Allocates.
    bool prepare(uint32_t sample_rate, uint32_t max_frames);

    // --- control thread ---
    void select(TapSource kind, uint32_t index) noexcept;
    // False, selecting nothing, for a track at or past `tracks` or a bus at
    // or past `buses`.
    bool select_checked(TapSource kind, uint32_t index, uint32_t tracks, uint32_t buses) noexcept;
    TapSource selected_kind() const noexcept;
    uint32_t selected_index() const noexcept;
    // The integrated, LRA and true-peak hold start again at the next callback.
    void request_reset() noexcept { reset_.store(true, std::memory_order_release); }
    // The document strip the selection names, so a reorder or a removal can
    // be followed (engine/control). The control thread's own; 0 for none.
    uint64_t document_id() const noexcept { return document_id_; }
    void set_document_id(uint64_t id) noexcept { document_id_ = id; }

    // --- audio thread ---
    // Once per callback, before the graph runs.
    void begin_block() noexcept SONORA_RT;
    // At each strip's post-fader meter: measures and writes only when
    // (kind, index) is the source latched for this callback.
    void feed(TapSource kind, uint32_t index, const float* const* lr,
              uint32_t frames) noexcept SONORA_RT {
        if (pack(kind, index) == active_.load(std::memory_order_relaxed) &&
            kind != TapSource::Off) {
            measure(lr, frames);
        }
    }

    // --- any thread (the publisher) ---
    const dsp::TrackMeter& meter() const noexcept { return meter_; }
    dsp::TrackMeter& meter() noexcept { return meter_; }
    // Moves on every source switch and reset the audio thread took up;
    // stored after source_start() and active_*(), with release.
    uint32_t generation() const noexcept { return generation_.load(std::memory_order_acquire); }
    // The first ring index of the current source.
    uint64_t source_start() const noexcept {
        return source_start_.load(std::memory_order_relaxed);
    }
    TapSource active_kind() const noexcept;
    uint32_t active_index() const noexcept;
    uint32_t decimation() const noexcept { return decimation_; }
    uint32_t sample_rate() const noexcept { return sample_rate_; }
    uint64_t pairs_written() const noexcept { return count_.load(std::memory_order_acquire); }
    // pair_ring_copy() over the tap's ring: at most `max` of the newest
    // pairs from index `from` on, into `out` (left, right), oldest first.
    std::size_t copy_pairs(uint64_t from, float* out, std::size_t max,
                           uint64_t* first) const noexcept;

private:
    static uint64_t pack(TapSource kind, uint32_t index) noexcept {
        return (uint64_t{static_cast<uint32_t>(kind)} << 32) | index;
    }
    void measure(const float* const* lr, uint32_t frames) noexcept SONORA_RT;

    std::atomic<uint64_t> selected_{0};   // control thread -> audio thread
    std::atomic<bool> reset_{false};
    // Latched by begin_block(); read by graph workers in the same callback.
    std::atomic<uint64_t> active_{0};
    std::atomic<uint64_t> shown_{0};      // active_ as the publisher sees it
    std::atomic<uint32_t> generation_{0};
    std::atomic<uint64_t> source_start_{0};
    dsp::TrackMeter meter_;
    std::unique_ptr<std::atomic<uint64_t>[]> slots_;
    std::atomic<uint64_t> count_{0};
    uint32_t sample_rate_ = 0;
    uint32_t decimation_ = 1;
    uint32_t phase_ = 0;       // audio thread: pairs to skip before the next kept one
    uint64_t document_id_ = 0;
};

}  // namespace sonora
