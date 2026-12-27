// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console's monitor section: mute, dim and mono on what the operator
// hears (ADR-0394). It works on the device's monitor outputs after everything
// has been written to them, so a bounce, a stem and the Master's meter, all
// taken earlier, never carry it. Off when the engine starts and when a session
// opens, and saved nowhere: a session that opened silent would be a fault to
// hunt.
#pragma once

#include <atomic>
#include <cstdint>

#include "sonora/rt.h"

namespace sonora {

class MonitorSection {
public:
    // -20 dB: the usual fixed step of a console's dim.
    static constexpr float kDimGain = 0.1f;

    // Any thread.
    void set_mute(bool on) { mute_.store(on, std::memory_order_relaxed); }
    void set_dim(bool on) { dim_.store(on, std::memory_order_relaxed); }
    void set_mono(bool on) { mono_.store(on, std::memory_order_relaxed); }
    bool mute() const { return mute_.load(std::memory_order_relaxed); }
    bool dim() const { return dim_.load(std::memory_order_relaxed); }
    bool mono() const { return mono_.load(std::memory_order_relaxed); }

    // The audio thread, once a callback, on its `n` frames. Every change
    // ramps across the callback. `left` and `right` may be one buffer, or
    // null for an output the device does not have.
    void process(float* left, float* right, uint32_t n) noexcept SONORA_RT;

private:
    std::atomic<bool> mute_{false};
    std::atomic<bool> dim_{false};
    std::atomic<bool> mono_{false};
    // Where the last callback ended.
    float gain_ = 1.0f;
    float sum_ = 0.0f;   // 0: left and right as they are; 1: their mean on both
};

}  // namespace sonora
