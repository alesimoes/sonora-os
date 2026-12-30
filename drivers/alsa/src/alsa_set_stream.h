// SPDX-License-Identifier: GPL-3.0-or-later
//
// One interface of an AlsaDeviceSet: its duplex, its thread and its frame
// clock. Private to the backend.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/alsa_device.h"
#include "sonora/audio_device_set.h"
#include "sonora/rt.h"

namespace sonora::alsa_set {

class SetStream {
public:
    // `duplex` already open as `info`. Every buffer the thread uses is sized
    // here. `xruns` is this device's count and outlives the stream.
    SetStream(std::unique_ptr<alsa::Duplex> duplex, const alsa::DuplexInfo& info, uint32_t index,
              int rt_priority, std::atomic<uint32_t>& xruns);
    ~SetStream();
    SetStream(const SetStream&) = delete;
    SetStream& operator=(const SetStream&) = delete;

    // Exactly one of them: the master's callback or a follower's stream.
    void bind(backend::ProcessCallback* master, backend::DeviceStream* follower) noexcept;
    bool start(std::string& error);
    // Joins the thread; begin()'s timeout bounds the wait. Idempotent.
    void stop() noexcept;

    const alsa::DuplexInfo& info() const { return info_; }
    // Any thread.
    uint64_t frames() const noexcept { return frames_.load(std::memory_order_acquire); }
    backend::DeviceState state() const noexcept {
        return static_cast<backend::DeviceState>(state_.load(std::memory_order_acquire));
    }
    // CLOCK_MONOTONIC-like steady ns of the last period, 0 before one.
    uint64_t last_period_ns() const noexcept { return last_ns_.load(std::memory_order_acquire); }
    int rt_granted() const noexcept { return rt_granted_.load(std::memory_order_acquire); }

private:
    void run() noexcept;
    // One period through the engine, then the commit's status. The commit
    // is the driver's and is not held to SONORA_RT; run_engine() is.
    alsa::Status cycle(const alsa::Cycle& cy) noexcept;
    void run_engine(const alsa::Cycle& cy) noexcept SONORA_RT;
    void set_up_thread() noexcept;

    std::unique_ptr<alsa::Duplex> duplex_;
    const alsa::DuplexInfo info_;
    const uint32_t index_;
    const int rt_priority_;
    backend::ProcessCallback* master_ = nullptr;
    backend::DeviceStream* follower_ = nullptr;

    std::vector<float> in_planar_, out_planar_;
    std::vector<const float*> in_bufs_;
    std::vector<float*> in_write_, out_bufs_;

    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> frames_{0};
    std::atomic<uint32_t>& xruns_;  // the set's, so it outlives this stream
    std::atomic<uint32_t> state_{0};
    std::atomic<uint64_t> last_ns_{0};
    std::atomic<int> rt_granted_{0};

    static_assert(std::atomic<uint64_t>::is_always_lock_free, "the frame clock must not lock");
};

}  // namespace sonora::alsa_set
