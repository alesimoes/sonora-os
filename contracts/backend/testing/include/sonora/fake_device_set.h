// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeDeviceSet (ADR-0289 §6): the DeviceSet provider's fake, for the clock
// domain, delay compensation and session binding tests. No thread and no
// clock: the test calls step(), and each step is one master period. Every
// follower's frame clock is derived from the master's frames and its drift
// exactly, so a test can assert a frame count, not a range.
//
// It models the real-time contract: open() sizes every buffer; step()
// allocates nothing, locks nothing and calls the callbacks the way a backend
// would (the master's ProcessCallback, then each follower's DeviceStream for
// every period its clock has completed).
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/audio_device_set.h"

namespace sonora::backend {

struct FakeDeviceSpec {
    // display_index is the fake's to set; sample_rate and the channels are
    // what the device offers.
    DeviceInfo info;
    // The device's clock against the master's, in parts per billion
    // (1 ppm = 1000). Ignored on the master, which is the reference.
    int64_t drift_ppb = 0;
    // Frames by which follower period k arrives late, k cycling through the
    // list: a late USB callback, then the ones held behind it at once. Never
    // early: no period is delivered before the device clock completes it.
    // Empty for none.
    std::vector<uint32_t> jitter;
    // The true analogue path, frames: a click entering the converter at
    // device frame t shows in the capture at t + in_latency; a sample played
    // at device frame t is heard at t + out_latency.
    uint32_t in_latency = 0;
    uint32_t out_latency = 0;
    // Device frames at which a click (1.0 on every capture channel) enters
    // the converter. Sorted, read with a cursor, never copied by step().
    std::vector<uint64_t> clicks;
    // The device's own frame at which it is unplugged: no period that would
    // reach it is delivered, and state() says Gone from then on.
    uint64_t unplug_at = UINT64_MAX;
};

class FakeDeviceSet final : public DeviceSet {
public:
    // `period` frames per callback on every device.
    FakeDeviceSet(std::vector<FakeDeviceSpec> devices, uint32_t period);
    ~FakeDeviceSet() override = default;

    std::vector<DeviceInfo> enumerate() override;
    bool open(const DeviceSetConfig& config, ProcessCallback& master,
              const std::vector<DeviceStream*>& followers, std::string& error) override;
    bool activate(std::string& error) override;
    void deactivate() noexcept override;

    uint32_t device_count() const override { return count_; }
    uint32_t sample_rate() const override { return rate_; }
    uint32_t buffer_frames() const override { return started_ ? period_ : 0; }
    uint64_t frames(uint32_t device) const noexcept SONORA_RT override;
    uint32_t xruns(uint32_t device) const noexcept SONORA_RT override;
    DeviceState state(uint32_t device) const noexcept SONORA_RT override;
    bool fatal() const override { return fatal_.load(std::memory_order_acquire); }
    std::string fatal_reason() const override { return fatal_why_; }

    // One master period, then every follower period that completes by the
    // master's new frame count. False, doing nothing, while not active or
    // once the master is gone. Allocation-free.
    bool step() noexcept;
    // Drops the next period device `device` would deliver and counts an
    // xrun, as a backend reports one. Control side, between steps.
    void inject_xrun(uint32_t device);
    // The device frame at which the first non-zero sample the engine wrote
    // to `device` is heard (output latency included); UINT64_MAX for none.
    uint64_t first_heard(uint32_t device) const;
    // A follower's periods delivered so far, frames.
    uint64_t delivered(uint32_t device) const;

    // The follower clock after `master_frames` master frames: exact, floor.
    static uint64_t device_clock(uint64_t master_frames, int64_t drift_ppb);

private:
    struct Open {
        const FakeDeviceSpec* spec = nullptr;
        DeviceStream* stream = nullptr;   // null on the master
        std::vector<float> in, out;       // channels x period, sized by open()
        std::vector<const float*> in_ptr;
        std::vector<float*> out_ptr;
        std::size_t click = 0;            // cursor into spec->clicks
        std::size_t jitter = 0;
        uint64_t delivered = 0;
        uint64_t heard = UINT64_MAX;
        bool drop_next = false;
        std::atomic<uint64_t> frames{0};
        std::atomic<uint32_t> xruns{0};
        std::atomic<uint32_t> state{0};
    };

    // Fills `d`'s capture for [start, start + period), calls `deliver` and
    // notes the first sound written. False when the device is gone first.
    bool run_period(Open& d, uint64_t start, bool master) noexcept;
    void fill_capture(Open& d, uint64_t start) noexcept;
    void note_heard(Open& d, uint64_t start) noexcept;

    std::vector<FakeDeviceSpec> specs_;
    uint32_t period_;
    uint32_t rate_ = 0;
    uint32_t count_ = 0;
    ProcessCallback* master_ = nullptr;
    std::unique_ptr<Open[]> open_;
    uint64_t master_frames_ = 0;
    bool active_ = false;
    bool started_ = false;
    std::atomic<bool> fatal_{false};
    // A literal, so step() can set it without allocating.
    const char* fatal_why_ = "";
};

}  // namespace sonora::backend
