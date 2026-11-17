// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop preview's one voice (ADR-0260 §4, ADR-0275). Two stereo slots of
// kLoopPreviewMaxSeconds at the session rate are allocated here, at session
// construction, and never again. The producer (LoopPreviewService, under
// its lock) fills a slot the audio thread cannot be reading and posts it
// through one atomic word; the audio thread takes the word, plays the slot
// with its own cursor and sums it into the monitor bus after the session
// mix. Why it stopped goes back through a RingBuffer the control thread
// drains.
//
// Two slots, not one, so a replacing start never waits for the audio thread
// to let go of the slot it plays: with the device stopped it never would.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

#include "sonora/api/loop_preview.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora::loop_preview {

struct VoiceEnd {
    std::uint32_t id;   // the producer's preview id
    std::uint32_t why;  // an api::LoopPreviewEnd; no initialisers, so RingBuffer may memset it
};
static_assert(std::is_trivially_copyable<VoiceEnd>::value, "RingBuffer memcpys its slots");

class PreviewVoice {
public:
    static constexpr int kSlots = 2;

    PreviewVoice(std::uint32_t sample_rate,
                 std::uint32_t max_seconds = api::kLoopPreviewMaxSeconds);
    PreviewVoice(const PreviewVoice&) = delete;
    PreviewVoice& operator=(const PreviewVoice&) = delete;

    std::uint32_t sample_rate() const { return sample_rate_; }
    std::int64_t capacity_frames() const { return capacity_; }

    // --- Producer: one thread at a time.
    // A slot the audio thread reads neither now nor after what is posted. A
    // start posted and not yet taken is withdrawn: its id lands in
    // `withdrawn` (0 for none), and it never sounded.
    int writable_slot(std::uint32_t& withdrawn);
    float* channel(int slot, int ch) { return slots_[slot].data[ch].data(); }
    // `frames` <= capacity_frames(), already written into `slot`.
    void post_start(int slot, std::int64_t frames, float gain, std::uint32_t id);
    // Stopped or Closed for whatever plays; returns the id of a start it
    // withdrew (0 for none).
    std::uint32_t post_end(api::LoopPreviewEnd why);

    // --- Audio thread. Adds the preview into `left`/`right`. `recording`:
    // a take records or starts in this period, which ends the preview.
    void process(float* left, float* right, std::uint32_t frames, bool recording) noexcept
        SONORA_RT;

    // --- Consumer (control thread).
    bool pop_end(VoiceEnd& out) { return ends_.read(&out, 1) == 1; }
    // Ends lost to a full ring: counted, never waited for.
    std::uint64_t end_overruns() const { return overruns_.load(std::memory_order_relaxed); }
    bool sounding() const { return sounding_.load(std::memory_order_relaxed); }

private:
    struct Slot {
        std::vector<float> data[2];
        std::int64_t frames = 0;  // producer-written before the release
        float gain = 1.0f;
    };
    void finish(api::LoopPreviewEnd why) noexcept SONORA_RT;

    const std::uint32_t sample_rate_;
    const std::int64_t capacity_;
    Slot slots_[kSlots];
    std::atomic<std::uint64_t> mailbox_{0};
    RingBuffer<VoiceEnd> ends_;
    std::atomic<std::uint64_t> overruns_{0};
    std::atomic<bool> sounding_{false};

    // Producer's view of which slot the audio thread holds (-1: none yet).
    int held_ = -1;
    int last_posted_ = -1;

    // Audio thread's own.
    int active_ = -1;
    std::uint32_t active_id_ = 0;
    std::int64_t cursor_ = 0;
};

}  // namespace sonora::loop_preview
