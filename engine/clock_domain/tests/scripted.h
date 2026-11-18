// SPDX-License-Identifier: GPL-3.0-or-later
//
// A DeviceSet whose follower clock the test scripts: it may start anywhere,
// stall (the device's frame clock stops and no period arrives) or rewind (a
// device restart resets the counter). The FakeDeviceSet models a healthy
// device; these are the faults the RT audit asked to be driven.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "rig.h"

namespace scripted {

class Set final : public sonora::backend::DeviceSet {
public:
    std::vector<sonora::backend::DeviceInfo> enumerate() override { return {}; }
    bool open(const sonora::backend::DeviceSetConfig&, sonora::backend::ProcessCallback&,
              const std::vector<sonora::backend::DeviceStream*>&, std::string&) override {
        return true;
    }
    bool activate(std::string&) override { return true; }
    void deactivate() noexcept override {}
    uint32_t device_count() const override { return 2; }
    uint32_t sample_rate() const override { return rig::kRate; }
    uint32_t buffer_frames() const override { return buffer_frames_; }
    uint64_t frames(uint32_t device) const noexcept SONORA_RT override {
        return device < 2 ? frames_[device].load(std::memory_order_acquire) : 0;
    }
    uint32_t xruns(uint32_t) const noexcept SONORA_RT override { return 0; }
    sonora::backend::DeviceState state(uint32_t device) const noexcept SONORA_RT override {
        return device < 2 ? state_[device] : sonora::backend::DeviceState::Closed;
    }
    bool fatal() const override { return false; }
    std::string fatal_reason() const override { return {}; }

    uint32_t buffer_frames_ = 0;
    std::atomic<uint64_t> frames_[2] = {{0}, {0}};
    sonora::backend::DeviceState state_[2] = {sonora::backend::DeviceState::Running,
                                              sonora::backend::DeviceState::Running};
};

struct Options {
    uint32_t period = 256;
    int64_t drift_ppb = 0;
    // Both clocks start here, as a device that has run for days would.
    uint64_t origin = 0;
    rig::Signal signal = rig::pattern;
    std::size_t capture_frames = 0;
};

// One master and one follower, stepped a master period at a time: the
// master's callback first, then every follower period its clock completed.
struct Rig {
    explicit Rig(const Options& o)
        : period(o.period), drift_ppb(o.drift_ppb), origin(o.origin), signal(o.signal),
          domain(set, config(o)), buf(o.period), ptr{buf.data()} {
        out.reserve(o.capture_frames);
        set.buffer_frames_ = o.period;
        set.frames_[0] = origin;
        set.frames_[1] = origin;
    }
    static cd::ClockDomainConfig config(const Options& o) {
        cd::ClockDomainConfig c;
        c.follower_channels = {1};
        c.max_period = o.period;
        return c;
    }
    cd::FollowerInput& follower() { return domain.follower(0); }

    void step() {
        domain.process(origin + master, period);
        const float* in = domain.input(0, 0);
        for (uint32_t f = 0; f < period && out.size() < out.capacity(); ++f) out.push_back(in[f]);
        master += period;
        set.frames_[0] = origin + master;
        if (stalled) return;
        running += period;
        const uint64_t clock = sonora::backend::FakeDeviceSet::device_clock(running, drift_ppb);
        while (delivered + period <= clock) deliver();
        set.frames_[1].store(origin + clock - rewound, std::memory_order_release);
    }
    void deliver() {
        for (uint32_t f = 0; f < period; ++f) buf[f] = signal(delivered + f);
        sonora::backend::AudioBlock b{};
        b.inputs = ptr;
        b.input_count = 1;
        b.nframes = period;
        b.frame_time = origin + delivered - rewound;
        follower().stream().transfer(b);
        delivered += period;
    }
    uint32_t step_until_locked(uint32_t limit) {
        for (uint32_t k = 1; k <= limit; ++k) {
            step();
            if (follower().lock_state() == cd::LockState::Locked) return k;
        }
        return limit + 1;
    }

    const uint32_t period;
    const int64_t drift_ppb;
    const uint64_t origin;
    const rig::Signal signal;
    Set set;
    cd::ClockDomain domain;
    std::vector<float> buf;
    const float* ptr[1];
    std::vector<float> out;
    uint64_t master = 0;     // master frames since origin
    uint64_t running = 0;    // master frames the follower's clock ran for
    uint64_t delivered = 0;  // follower frames delivered since origin
    uint64_t rewound = 0;    // frames the follower's counter was set back by
    bool stalled = false;
};

}  // namespace scripted
