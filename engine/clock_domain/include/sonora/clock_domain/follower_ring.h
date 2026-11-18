// SPDX-License-Identifier: GPL-3.0-or-later
//
// The follower's half of a clock domain (ADR-0289 §2, §7): the DeviceStream
// a follower's backend thread calls. It only copies the period into a
// preallocated SPSC ring of interleaved frames. A jump of the device's frame
// clock (a backend xrun) is filled in place with exactly that many frames of
// silence, so the ring stays centred and the master sees where the hole is;
// a full ring drops the rest of the period and counts it, never waiting.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/audio_device_set.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora::clock_domain {

class FollowerOutput;

// What the writer tells the reader about a hole: the ring index (frames the
// writer had put in the ring before it) and the frames, + filled, - dropped.
// A clock reset carries how far the counter went back; the ring's frames
// around it are continuous.
enum class RingEventKind : uint32_t { Hole = 0, ClockReset = 1 };

struct RingEvent {
    uint64_t ring_index;
    int64_t frames;
    RingEventKind kind;
};

class FollowerRing final : public backend::DeviceStream {
public:
    // `max_period`: the longest period the follower will deliver; a longer
    // one is dropped as an overrun. Capacity: `ring_periods` x max_period.
    FollowerRing(uint32_t channels, uint32_t max_period, uint32_t ring_periods);

    // Control thread, before the stream is handed to DeviceSet::open: where
    // the follower's outputs come from. Without one they are silence.
    void set_output(FollowerOutput* output) noexcept { output_ = output; }

    // The follower's real-time thread.
    void transfer(const backend::AudioBlock& block) noexcept SONORA_RT override;

    // The reader's side (the master's audio thread).
    uint32_t channels() const noexcept { return channels_; }
    std::size_t capacity_frames() const noexcept { return capacity_frames_; }
    std::size_t fill() const noexcept { return ring_.read_space() / channels_; }
    // Whole interleaved frames, at most `frames`; returns how many.
    std::size_t read(float* interleaved, std::size_t frames) noexcept SONORA_RT;
    bool pop_event(RingEvent& event) noexcept SONORA_RT;
    // Frames the writer could not put in the ring, ever. Any thread.
    uint64_t dropped_frames() const noexcept { return dropped_.load(std::memory_order_acquire); }
    uint32_t overruns() const noexcept { return overruns_.load(std::memory_order_acquire); }
    // Events lost because the event ring itself was full.
    uint32_t lost_events() const noexcept { return lost_events_.load(std::memory_order_acquire); }

private:
    std::size_t room_frames() const noexcept SONORA_RT;
    void interleave(const backend::AudioBlock& block) noexcept SONORA_RT;
    // Writes whole frames; the rest is counted as an overrun.
    void write_frames(const float* interleaved, std::size_t frames) noexcept SONORA_RT;
    void fill_gap(uint64_t frames) noexcept SONORA_RT;
    void push_event(int64_t frames, RingEventKind kind = RingEventKind::Hole) noexcept SONORA_RT;

    const uint32_t channels_;
    const uint32_t max_period_;
    RingBuffer<float> ring_;
    const std::size_t capacity_frames_;
    RingBuffer<RingEvent> events_;
    std::vector<float> scratch_;   // max_period x channels, interleaved
    std::vector<float> zeros_;     // same size, never written
    FollowerOutput* output_ = nullptr;
    uint64_t next_time_ = 0;       // writer-owned
    bool started_ = false;         // writer-owned
    uint64_t written_ = 0;         // writer-owned: frames put in the ring
    std::atomic<uint64_t> dropped_{0};
    std::atomic<uint32_t> overruns_{0};
    std::atomic<uint32_t> lost_events_{0};

    // Read by the master's thread while the follower's writes them.
    static_assert(std::atomic<uint64_t>::is_always_lock_free, "dropped_ must not lock");
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "the counters must not lock");
};

}  // namespace sonora::clock_domain
