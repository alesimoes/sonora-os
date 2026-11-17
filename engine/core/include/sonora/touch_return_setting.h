// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>

namespace sonora {

// The AutoMatch time while the engine runs (ADR-0027 §8, ADR-0233): the
// control thread stores what SetAutomatchMs accepted and the audio thread
// reads it at a Touch release, so the next glide takes the new length without
// a new session. engine/core may not see contracts/api, so the range is
// SessionConfig's own, which the contract's kAutomatchMinMs/MaxMs mirror.
//
// One relaxed atomic: the time is a lone value with nothing to publish
// alongside it, and a glide that starts one callback late on the old length
// is inaudible. A refusal keeps the old value, so the engine never glides on
// a time the Preferences page did not show.
class TouchReturnSetting {
public:
    static constexpr uint32_t kMinMs = 10;
    static constexpr uint32_t kMaxMs = 5000;
    static constexpr uint32_t kDefaultMs = 250;

    TouchReturnSetting() = default;
    explicit TouchReturnSetting(uint32_t ms) { set(ms); }

    static constexpr bool in_range(uint32_t ms) { return ms >= kMinMs && ms <= kMaxMs; }

    // Control thread. False, and the old time kept, when `ms` is out of range.
    bool set(uint32_t ms) {
        if (!in_range(ms)) return false;
        ms_.store(ms, std::memory_order_relaxed);
        return true;
    }

    // Audio thread: one relaxed load.
    uint32_t ms() const { return ms_.load(std::memory_order_relaxed); }

    // Audio thread: the glide in frames at `sample_rate`, at least one so a
    // return always ends. 64-bit: 5000 ms at 768 kHz overflows 32 bits mid-way.
    uint32_t frames(uint32_t sample_rate) const {
        const uint64_t f = static_cast<uint64_t>(sample_rate) * ms() / 1000;
        return f == 0 ? 1u : static_cast<uint32_t>(f);
    }

private:
    std::atomic<uint32_t> ms_{kDefaultMs};
};

static_assert(std::atomic<uint32_t>::is_always_lock_free,
              "the audio thread's load must not take a lock");

}  // namespace sonora
