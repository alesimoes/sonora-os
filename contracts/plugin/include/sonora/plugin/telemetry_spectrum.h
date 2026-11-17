// SPDX-License-Identifier: GPL-3.0-or-later
//
// The spectrum tap of the telemetry region, layout version 2 (ADR-0272
// decision 4): a single-producer single-consumer ring of mono samples, one
// before the processor and one after it, from which the engine's control
// thread computes the spectrum an editor draws behind its curve.
//
// Writer: the plugin's audio thread, and only while the reader has asked
// for it (TelemetryBlock::spectrum_wanted). One copy per block, no FFT, no
// lock, no allocation; a writer never waits for the reader. A full ring
// overwrites its oldest samples: the reader notices it was lapped and
// counts what it lost.
//
// Lapping is detected the seqlock way. The writer publishes `claimed`
// (the end of the samples it is about to write) before it touches a slot
// and `written` after; a reader that copied a slot and then sees `claimed`
// past that slot's lap drops what it copied from it. A reader therefore
// never returns a sample of the wrong lap, and it never spins.
//
// Trust: in an out-of-process host the plugin can write any word here. The
// reader only masks the indices (never an offset out of the ring) and
// replaces a non-finite sample by 0.
//
// Platform-neutral (ADR-0008): fixed-width integers and std::atomic.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

#include "sonora/plugin/protocol.h"
#include "sonora/rt.h"

namespace sonora::plugin {

// A power of two, so an index is masked rather than divided; 2048 is the
// engine's FFT length (ADR-0272: Hann 2048), so one full ring is one frame.
inline constexpr uint32_t kSpectrumRingSamples = 2048;
static_assert((kSpectrumRingSamples & (kSpectrumRingSamples - 1)) == 0,
              "the spectrum ring is a power of two");

struct SpectrumRing {
    // Sample counts since the block was made; they wrap at 2^32, and every
    // comparison is a wrapping difference, which stays exact as long as a
    // reader is never 2^31 samples behind (12 hours at 48 kHz; a reader that
    // far behind is lapped and resynchronised long before).
    alignas(kCacheLine) std::atomic<uint32_t> claimed;
    std::atomic<uint32_t> written;
    std::atomic<float> samples[kSpectrumRingSamples];

    // --- writer (the plugin's audio thread; one writer per ring) ---------
    // The mono sum of `channels` channels of `frames` samples. A block
    // longer than the ring keeps only its newest kSpectrumRingSamples.
    // Returns how many samples were not finite (written as 0).
    uint32_t push(const float* const* ch, uint32_t channels, uint32_t frames) noexcept SONORA_RT {
        if (ch == nullptr || channels == 0 || frames == 0) return 0;
        uint32_t skip = 0;
        if (frames > kSpectrumRingSamples) skip = frames - kSpectrumRingSamples;
        const uint32_t start = written.load(std::memory_order_relaxed) + skip;
        const uint32_t n = frames - skip;
        claimed.store(start + n, std::memory_order_relaxed);
        // The claim must be visible before any slot changes (seqlock writer).
        std::atomic_thread_fence(std::memory_order_release);
        const float scale = 1.0f / static_cast<float>(channels);
        uint32_t bad = 0;
        for (uint32_t i = 0; i < n; ++i) {
            float s = 0.0f;
            for (uint32_t c = 0; c < channels; ++c) s += ch[c] != nullptr ? ch[c][skip + i] : 0.0f;
            s *= scale;
            if (!std::isfinite(s)) {
                s = 0.0f;
                ++bad;
            }
            samples[(start + i) & (kSpectrumRingSamples - 1)].store(s, std::memory_order_relaxed);
        }
        written.store(start + n, std::memory_order_release);
        return bad;
    }

    // --- reader (the engine's control thread; one reader per ring) -------
    // Copies the samples from `cursor` to the newest, oldest first, at most
    // `max`, and moves `cursor` past them. Samples the writer overwrote
    // before they were read are skipped and added to `lost`; so are the
    // older ones when more than `max` are waiting (the newest matter for a
    // spectrum). Returns how many were copied. Wait-free.
    uint32_t read(uint32_t& cursor, float* out, uint32_t max, uint32_t& lost) const noexcept {
        if (out == nullptr || max == 0) return 0;
        if (max > kSpectrumRingSamples) max = kSpectrumRingSamples;
        const uint32_t end = written.load(std::memory_order_acquire);
        uint32_t avail = end - cursor;
        if (avail > 0x80000000u) {
            // The cursor is "ahead" of the writer: a scribbled index or a
            // reader that started on a stale value. Resynchronise.
            cursor = end;
            return 0;
        }
        if (avail > max) {
            lost += avail - max;
            cursor = end - max;
            avail = max;
        }
        for (uint32_t i = 0; i < avail; ++i) {
            out[i] = samples[(cursor + i) & (kSpectrumRingSamples - 1)].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        // Every slot the writer may have started on since `end` belongs to a
        // sample of index claimed - kSpectrumRingSamples or later; what we
        // copied from before that is suspect and dropped.
        const uint32_t claim = claimed.load(std::memory_order_relaxed);
        const uint32_t oldest_safe = claim - kSpectrumRingSamples;
        uint32_t drop = 0;
        if (claim - cursor > kSpectrumRingSamples && claim - cursor <= 0x80000000u) {
            drop = oldest_safe - cursor;
            if (drop > avail) drop = avail;
        }
        for (uint32_t i = drop; i < avail; ++i) {
            const float v = out[i];
            out[i - drop] = std::isfinite(v) ? v : 0.0f;
        }
        lost += drop;
        cursor += avail;
        return avail - drop;
    }

    void init() noexcept {
        claimed.store(0, std::memory_order_relaxed);
        written.store(0, std::memory_order_relaxed);
        for (auto& s : samples) s.store(0.0f, std::memory_order_relaxed);
    }
};

}  // namespace sonora::plugin
