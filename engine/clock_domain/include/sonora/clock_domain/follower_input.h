// SPDX-License-Identifier: GPL-3.0-or-later
//
// The master's half of one follower (ADR-0289 §2, §7): once per master
// period it reads the follower's ring through the resampler into a period
// of planar input at the master's clock, measures the fill against the
// follower's frame clock and lets the servo set the next ratio.
//
// The servo's error is counted, not sampled: the follower's frames
// (DeviceSet::frames) less what the resampler has consumed. That moves
// smoothly as the clocks drift, where the ring's own fill steps by a whole
// period each time a follower callback lands. Holding it constant holds the
// ring's mean fill where the prefill put it, half the ring; a ring pushed
// off centre by late or lost periods is put back by a marked jump
// (underrun silence, recentre drop), never by the servo.
//
// Every jump in the stream becomes a Discontinuity with its exact frame
// count, queued for the control thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "sonora/clock_domain/discontinuity.h"
#include "sonora/clock_domain/drift_servo.h"
#include "sonora/clock_domain/follower_ring.h"
#include "sonora/clock_domain/sinc_resampler.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora::clock_domain {

struct FollowerConfig {
    uint32_t channels = 2;
    // The longest master or follower period; every buffer is sized from it.
    uint32_t max_period = 1024;
    uint32_t ring_periods = 4;
    ServoConfig servo;
};

class FollowerInput {
public:
    explicit FollowerInput(const FollowerConfig& config);

    // Handed to DeviceSet::open for this follower.
    backend::DeviceStream& stream() noexcept { return ring_; }
    // Control thread, before stream() is handed out: the playback half its
    // device thread renders (FollowerOutput).
    void attach_output(FollowerOutput* output) noexcept { ring_.set_output(output); }

    // Control thread, any time: the follower and the master share a clock
    // (ADR-0125), so the ratio is held at exactly 1 and the stream is a
    // copy. Takes effect at the next period.
    void set_shared_clock(bool shared) noexcept { shared_.store(shared, std::memory_order_release); }

    // The master's audio thread, once per period. `master_frame`: the
    // master's frame_time; `device_frames`: DeviceSet::frames() of this
    // follower. After it, channel(c) holds nframes frames. A period longer
    // than max_period is refused: the whole buffer is silence, counted.
    // A device_frames that stops (a stalled clock) or goes back (a restart)
    // unlocks the servo and re-seats its reference when the clock runs on.
    void pull(uint64_t master_frame, uint64_t device_frames, uint32_t nframes) noexcept SONORA_RT;
    // The follower is gone: silence from now on, no more markers.
    void gone() noexcept SONORA_RT;
    const float* channel(uint32_t c) const noexcept { return &out_[c * max_period_]; }
    uint32_t channels() const noexcept { return channels_; }

    // Any thread.
    LockState lock_state() const noexcept {
        return static_cast<LockState>(state_.load(std::memory_order_acquire));
    }
    double ratio() const noexcept { return ratio_.load(std::memory_order_acquire); }
    // Fill error in frames at the last period (positive: fuller than target).
    double fill_error() const noexcept { return error_.load(std::memory_order_acquire); }
    uint32_t underruns() const noexcept { return underruns_.load(std::memory_order_acquire); }
    // Periods refused for being longer than max_period.
    uint32_t oversize_periods() const noexcept { return oversize_.load(std::memory_order_acquire); }
    uint32_t overruns() const noexcept { return ring_.overruns(); }
    std::size_t ring_fill() const noexcept { return ring_.fill(); }
    std::size_t ring_capacity() const noexcept { return ring_.capacity_frames(); }
    // Master frames from a follower frame entering the ring to it leaving
    // the resampler, at the target fill: what S3 folds into the path.
    uint32_t latency_frames() const noexcept { return latency_; }

    // Control thread: the next discontinuity, oldest first.
    bool pop_marker(Discontinuity& out) noexcept { return markers_.read(&out, 1) == 1; }
    uint32_t lost_markers() const noexcept {
        return lost_markers_.load(std::memory_order_acquire) + ring_.lost_events();
    }

private:
    void apply_clock_mode() noexcept SONORA_RT;
    void drain_events(uint64_t master_frame) noexcept SONORA_RT;
    void feed(uint64_t master_frame, uint32_t frames) noexcept SONORA_RT;
    void recentre(uint64_t master_frame) noexcept SONORA_RT;
    void servo(uint64_t master_frame, uint64_t device_frames) noexcept SONORA_RT;
    // False while the follower's clock is stalled; notes a rewind.
    bool track_clock(uint64_t device_frames) noexcept SONORA_RT;
    // After a stall the ring is empty: owe the silence that centres it.
    void refill(uint64_t master_frame) noexcept SONORA_RT;
    void silence() noexcept SONORA_RT;
    uint64_t to_master(uint64_t master_frame, uint64_t stream_index) const noexcept SONORA_RT;
    void mark(uint64_t master_frame, int64_t frames, DiscontinuityCause cause) noexcept SONORA_RT;

    const uint32_t channels_;
    const uint32_t max_period_;
    FollowerRing ring_;
    SincResampler resampler_;
    DriftServo servo_;
    RingBuffer<Discontinuity> markers_;
    std::vector<float> fetch_;      // interleaved, one fetch at most
    std::vector<float> out_;        // planar, channels x max_period
    std::vector<float*> out_ptr_;
    // Silence frames still owed to the stream before the ring's next frame.
    uint64_t pending_silence_;
    // Stream bookkeeping, master thread only. The stream is everything fed
    // to the resampler: ring frames and the master's silence.
    uint64_t ring_read_ = 0;        // frames taken out of the ring
    uint64_t silence_ = 0;          // frames of silence fed, prefill included
    uint64_t removed_ = 0;          // ring frames dropped by recentre()
    double period_start_ = 0.0;     // resampler position at the period's start
    uint64_t start_whole_ = 0;      // the same, whole frames
    double start_frac_ = 0.0;       // and its fraction
    // The servo's error reference: the follower's clock at the first period
    // (a device may start its count anywhere), and the offset a stall or a
    // restart re-seated it by.
    uint64_t origin_ = 0;
    uint64_t last_device_ = 0;
    bool clock_seen_ = false;
    bool stalled_ = false;
    bool reseat_ = false;
    double offset_ = 0.0;
    double last_error_ = 0.0;
    uint32_t latency_;
    bool pinned_ = false;
    bool gone_ = false;
    std::atomic<bool> shared_{false};
    std::atomic<uint32_t> state_{0};
    std::atomic<double> ratio_{1.0};
    std::atomic<double> error_{0.0};
    std::atomic<uint32_t> underruns_{0};
    std::atomic<uint32_t> lost_markers_{0};
    std::atomic<uint32_t> oversize_{0};

    // Read by the control thread while the master's audio thread writes.
    static_assert(std::atomic<bool>::is_always_lock_free, "shared_ must not lock");
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "the counters must not lock");
    static_assert(std::atomic<double>::is_always_lock_free, "ratio_ and error_ must not lock");
};

}  // namespace sonora::clock_domain
