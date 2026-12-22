// SPDX-License-Identifier: GPL-3.0-or-later
//
// Real-time bounce's tap on the master bus (ui.mixer.bounce): the audio
// thread pushes what it sends the master outputs, interleaved L/R, into a
// ring a worker drains to disk. A chunk that does not fit whole is dropped
// and counted, never waited for, so the ring stays frame-aligned.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "sonora/dropout_ring.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora {

class MasterTap {
public:
    // `frames` of headroom before an overrun.
    explicit MasterTap(std::size_t frames) : ring_(frames * 2 + 2) {}

    // Control thread, before the tap is installed: frames of the timeline
    // before `frame` are not taken (ADR-0302), so a roll that starts with a
    // warm-up records from `frame` exactly. 0 takes every rolled frame.
    // `lead` (ADR-0384): under delay compensation the master at playhead p
    // holds the timeline's p - lead, so `frame` is start + lead; a disk
    // miss is marked at the playhead that read it, whose audio reaches the
    // file lead frames later.
    void start_at(uint64_t frame, uint64_t lead = 0) {
        mark_lead_.store(lead <= frame ? lead : frame, std::memory_order_relaxed);
        start_at_.store(frame, std::memory_order_release);
    }

    // Audio thread. Only while the transport rolls, so the file starts at
    // the first rolled frame; `from` is the timeline frame of l[0] and r[0].
    // The gate is one atomic load and a compare: nothing waits.
    void push(const float* l, const float* r, uint32_t n, uint64_t from) noexcept SONORA_RT {
        const uint64_t gate = start_at_.load(std::memory_order_acquire);
        if (from + n <= gate) return;
        const uint32_t skip = from < gate ? static_cast<uint32_t>(gate - from) : 0;
        const uint64_t lost = lost_.load(std::memory_order_relaxed);
        push(l + skip, r + skip, n - skip);
        const uint64_t at = from + skip - gate;
        reached_.store(at + (n - skip), std::memory_order_relaxed);
        if (lost_.load(std::memory_order_relaxed) != lost) marks_.push(at, kDropoutTap);
    }

    // Audio thread: the block from `from` was not served whole (ADR-0306).
    // Before the gate it is not in the file and is not a dropout of it.
    void mark(uint64_t from, uint8_t kind) noexcept SONORA_RT {
        const uint64_t gate = start_at_.load(std::memory_order_acquire) -
                              mark_lead_.load(std::memory_order_relaxed);
        if (from < gate) return;
        marks_.push(from - gate, kind);
    }

    void push(const float* l, const float* r, uint32_t n) noexcept SONORA_RT {
        constexpr uint32_t kPiece = 256;
        float buf[2 * kPiece];
        for (uint32_t done = 0; done < n;) {
            const uint32_t k = n - done < kPiece ? n - done : kPiece;
            if (ring_.write_space() < std::size_t{2} * k) {
                lost_.fetch_add(k, std::memory_order_relaxed);
            } else {
                for (uint32_t i = 0; i < k; ++i) {
                    buf[2 * i] = l[done + i];
                    buf[2 * i + 1] = r[done + i];
                }
                ring_.write(buf, std::size_t{2} * k);
            }
            done += k;
        }
    }

    // Worker thread: interleaved floats, a whole number of frames.
    std::size_t read(float* dst, std::size_t frames) {
        return ring_.read(dst, frames * 2) / 2;
    }
    std::size_t frames_available() const { return ring_.read_space() / 2; }
    // Frames the audio thread had no room for: the take has a hole.
    uint64_t lost_frames() const { return lost_.load(std::memory_order_relaxed); }
    // The file frame the roll has reached, for a dropout only another
    // thread sees (a backend xrun, a plug-in host's refusal).
    uint64_t reached() const { return reached_.load(std::memory_order_relaxed); }
    DropoutRing& marks() { return marks_; }

private:
    RingBuffer<float> ring_;
    std::atomic<uint64_t> lost_{0};
    std::atomic<uint64_t> start_at_{0};
    std::atomic<uint64_t> mark_lead_{0};
    std::atomic<uint64_t> reached_{0};
    DropoutRing marks_;
};

}  // namespace sonora
