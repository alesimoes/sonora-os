// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop preview's one voice (ADR-0260 §4): the Loops panel auditions a
// loop through the engine. Two stereo slots, sized when the voice is built,
// so a new preview can load into one while the other still sounds; the
// control thread fills a slot off the audio thread and hands it over with a
// command through a ring. The audio thread reads the slot with its own
// cursor and adds it to the monitor outputs after the session mix. A take
// ends it in the period it starts, and nothing of it reaches an input.
//
// Slot ownership is one atomic per slot: Free -> Loading (control thread,
// claim()) -> Queued (play()) -> Playing -> Fading (audio thread) -> Free.
// Nobody waits: a slot that is not Free is not taken.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "sonora/process_callback.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora {

class LoopPreviewVoice {
public:
    static constexpr int kSlots = 2;
    static constexpr int kNoSlot = -1;
    // Frames a start ramps in and a stop ramps out over, so neither clicks.
    static constexpr uint32_t kRampFrames = 64;
    // Why a preview ended; the values of api::LoopPreviewEnd, which this
    // module does not include (ADR-0007: engine/core knows no wire).
    static constexpr uint32_t kFinished = 0;
    static constexpr uint32_t kStopped = 1;
    static constexpr uint32_t kReplaced = 2;
    static constexpr uint32_t kRecording = 3;
    static constexpr uint32_t kClosed = 4;

    // Plain, so the rings may clear them with memset.
    struct Ended {
        uint32_t id;
        uint32_t why;
    };

    // Allocates both slots, `max_frames` stereo frames each.
    explicit LoopPreviewVoice(std::size_t max_frames);

    std::size_t max_frames() const { return max_frames_; }

    // --- control thread ---
    // A Free slot, now Loading and the caller's to fill; kNoSlot when both
    // are busy (one sounds and one waits to start).
    int claim();
    // A Loading slot's channel (0 left, 1 right), max_frames() long.
    float* channel(int slot, int ch) { return slot_data_[slot].get() + ch * max_frames_; }
    // A Loading slot the caller gives up.
    void release(int slot);
    // Starts the Loading `slot`'s first `frames` frames at `gain`, replacing
    // what plays. `id` comes back in its Ended. False when the command ring
    // is full; the slot is then Free again.
    bool play(int slot, std::size_t frames, float gain, uint32_t id);
    // Ends what plays (or will) with `why`. False when the ring is full.
    bool stop(uint32_t why);
    // The next preview that stopped sounding, in order.
    bool next_ended(Ended& out) { return ended_.read(&out, 1) == 1; }
    // Ended records the audio thread had no room for.
    uint64_t lost_ended() const { return lost_ended_.load(std::memory_order_relaxed); }

    // --- audio thread ---
    // Once per callback, after the mix: adds the preview to outputs `out_l`
    // and `out_r` (skipped when the block has no such output). `take`: the
    // block records or counts off; what plays then ends as kRecording.
    void render(const backend::AudioBlock& block, uint32_t out_l, uint32_t out_r,
                bool take) noexcept SONORA_RT;

private:
    enum State : uint32_t { kFree = 0, kLoading, kQueued, kPlaying, kFading };
    enum Kind : uint32_t { kPlay = 0, kStop };
    struct Command {
        uint32_t kind;
        int32_t slot;
        uint64_t frames;
        float gain;
        uint32_t id;
        uint32_t why;
    };
    // What the audio thread reads from: the preview, or the one fading out.
    struct Cursor {
        int slot = kNoSlot;
        uint64_t pos = 0;
        uint64_t frames = 0;
        float gain = 0.0f;
        uint32_t id = 0;
        uint32_t ramp = 0;  // frames left of the fade-out; the voice: of the fade-in
    };

    void apply(const Command& c) noexcept SONORA_RT;
    void fade_out(uint32_t why) noexcept SONORA_RT;
    void post_ended(uint32_t id, uint32_t why) noexcept SONORA_RT;
    void free_slot(Cursor& c) noexcept SONORA_RT;
    void mix(Cursor& c, bool fading, float* l, float* r, uint32_t n) noexcept SONORA_RT;

    const std::size_t max_frames_;
    std::unique_ptr<float[]> slot_data_[kSlots];
    std::atomic<uint32_t> state_[kSlots];
    RingBuffer<Command> commands_{16};
    RingBuffer<Ended> ended_{16};
    std::atomic<uint64_t> lost_ended_{0};
    Cursor voice_;
    Cursor fade_;
};

}  // namespace sonora
