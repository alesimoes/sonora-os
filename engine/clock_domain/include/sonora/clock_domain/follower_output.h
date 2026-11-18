// SPDX-License-Identifier: GPL-3.0-or-later
//
// The playback direction of one follower (ADR-0289 §2; plan
// drivers.multi_interface S5): what the session writes to a follower's
// outputs, carried to that device at its own clock.
//
// The master's audio thread push()es each period into an SPSC ring of
// interleaved frames. The follower's thread render()s its period out of the
// ring through a resampler running at the inverse of the input servo's ratio
// (the same two clocks, the other way round), trimmed by a slow term on the
// outstanding frames so the ring holds its centre. A follower pinned to the
// master's clock (ADR-0125) runs at exactly 1: a copy, bit for bit.
//
// The stream's latency is the input's (same prefill, same resampler), so
// DeviceLatency::domain_frames covers both directions. A short ring is
// counted on either side, never waited on; a fill pushed two periods off
// where it settled is put back by dropping or inserting frames, counted.
// Unverified on hardware: the output delay holds where it settled at lock,
// which is the prefill to within one period of callback phase.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "sonora/audio_device_set.h"
#include "sonora/clock_domain/sinc_resampler.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora::clock_domain {

class FollowerInput;

struct FollowerOutputConfig {
    uint32_t channels = 2;
    uint32_t max_period = 1024;
    uint32_t ring_periods = 4;
};

class FollowerOutput {
public:
    // `clock` is the same follower's input half: its ratio and lock state
    // steer this one. It must outlive the output.
    FollowerOutput(const FollowerOutputConfig& config, const FollowerInput& clock);

    // The master's audio thread, once per period: `count` planes of
    // `nframes` (a null plane is silence). Frames that do not fit are an
    // overrun, counted.
    void push(const float* const* planes, uint32_t count, uint32_t nframes) noexcept SONORA_RT;

    // The follower's thread: fills every output of `block`.
    void render(const backend::AudioBlock& block) noexcept SONORA_RT;

    uint32_t channels() const noexcept { return channels_; }
    uint32_t latency_frames() const noexcept { return latency_; }
    // Any thread.
    uint32_t overruns() const noexcept { return overruns_.load(std::memory_order_acquire); }
    uint32_t underruns() const noexcept { return underruns_.load(std::memory_order_acquire); }
    uint32_t recentres() const noexcept { return recentres_.load(std::memory_order_acquire); }
    uint32_t oversize_periods() const noexcept { return oversize_.load(std::memory_order_acquire); }
    // The ratio the last render ran at (master frames per follower frame).
    double ratio() const noexcept { return ratio_.load(std::memory_order_acquire); }

private:
    std::size_t fill() const noexcept SONORA_RT { return ring_.read_space() / channels_; }
    void steer() noexcept SONORA_RT;
    void measure() noexcept SONORA_RT;
    void recentre(double error) noexcept SONORA_RT;
    void feed(uint32_t frames) noexcept SONORA_RT;

    const FollowerInput& clock_;
    const uint32_t channels_;
    const uint32_t max_period_;
    const uint64_t prefill_;
    const uint32_t latency_;
    RingBuffer<float> ring_;
    const std::size_t capacity_frames_;
    SincResampler resampler_;
    std::vector<float> push_scratch_;   // master-owned, interleaved
    std::vector<float> fetch_;          // follower-owned, interleaved
    std::vector<float> out_;            // follower-owned, planar
    std::vector<float*> out_ptr_;

    // Frames the master put in the ring, the prefill included.
    std::atomic<uint64_t> pushed_;
    // Follower-owned: silence fed and ring frames dropped, both outside pushed_.
    uint64_t inserted_ = 0;
    uint64_t dropped_ = 0;
    uint64_t owed_ = 0;      // inserted_ not yet fed to the resampler
    double mean_error_ = 0.0;
    double centre_ = 0.0;
    bool centred_ = false;
    uint32_t settling_ = 0;
    bool pinned_ = false;
    std::atomic<double> ratio_{1.0};
    std::atomic<uint32_t> overruns_{0};
    std::atomic<uint32_t> underruns_{0};
    std::atomic<uint32_t> recentres_{0};
    std::atomic<uint32_t> oversize_{0};

    static_assert(std::atomic<uint64_t>::is_always_lock_free, "pushed_ must not lock");
    static_assert(std::atomic<double>::is_always_lock_free, "ratio_ must not lock");
};

}  // namespace sonora::clock_domain
