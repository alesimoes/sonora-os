// SPDX-License-Identifier: GPL-3.0-or-later
//
// When a timer-paced host looks for its next block (ADR-0012 §1.3, the
// default until the futex wake is measured on bare metal, auditor A1). No
// clock and no sleep in here: the caller passes the time and sleeps until
// what wake_at() answers, so a test can play any schedule.
//
// The host never sleeps past a callback that may still give it a block. It
// used to: it stopped looking half a period after the expected start, and a
// host that ended its block after the next callback had begun slept a whole
// period over that callback's submit. One late callback then left every host
// a period behind, block after block, and the longest chains missed.
#pragma once

#include <algorithm>
#include <cstdint>

#include "sonora/plugin/protocol.h"

namespace sonora::plugin_host {

// How long after a callback's start the host first looks for its submit
// (placeholder), and the step while it waits for one that is late.
inline constexpr uint64_t kTimerOffsetNs = 150'000;
inline constexpr uint64_t kLatePollNs = 50'000;
// The sleep while the engine is not calling back at all.
inline constexpr uint64_t kStaleSleepNs = 10'000'000;

class TimerPacer {
public:
    explicit TimerPacer(uint64_t period_ns) noexcept : period_(period_ns) {}

    // Nothing is known of the last callbacks: the thread was parked.
    void reset() noexcept { served_ = open_ = 0; }

    // A new block. `cb` is the clock's callback_ns read BEFORE the block was
    // seen, `tick` the clock's tick read after `cb`. The block is callback
    // cb's when an earlier look during cb had none, or when cb is the one
    // after the last that gave a block. Otherwise it may be an older
    // callback's, and cb's own is still to come.
    void found(uint64_t cb, uint32_t tick) noexcept {
        const bool next = served_ != 0 && cb > served_ && cb - served_ < period_ + period_ / 2;
        if (cb == open_ || next) {
            served_ = cb;
            return;
        }
        if (cb == served_) return;
        open_ = cb;
        open_tick_ = tick;
    }

    // No new block: when to look again. `tick` is read after `cb`.
    uint64_t wake_at(uint64_t cb, uint32_t tick, uint64_t now) noexcept {
        // No callback yet, or none for several periods: the engine is not
        // running its graph. Polling would be wasted wakes; the cost is a
        // few missed blocks when it starts again.
        if (cb == 0 || now > cb + 4 * period_) {
            reset();
            return now + kStaleSleepNs;
        }
        if (cb != served_) {
            if (cb != open_) {
                open_ = cb;
                open_tick_ = tick;
            } else if (tick != open_tick_) {
                served_ = cb;  // it ended, and gave this host nothing
            }
            if (now >= cb + period_) served_ = cb;
            if (cb != served_) return now + step(cb, now);
        }
        const uint64_t expected = cb + period_;
        if (now >= expected + kTimerOffsetNs) return now + step(expected, now);
        return plugin::next_wake_ns(cb, period_, kTimerOffsetNs, now);
    }

private:
    // Fine while the block is due, coarser once half the period has gone, so
    // a host the plan leaves out does not poll at full rate all period long.
    uint64_t step(uint64_t start, uint64_t now) const noexcept {
        return now < start + period_ / 2 ? kLatePollNs : std::max(kLatePollNs, period_ / 32);
    }

    uint64_t period_;
    uint64_t served_ = 0;  // the last callback with nothing more for this host
    uint64_t open_ = 0;    // a callback that may still submit to it
    uint32_t open_tick_ = 0;
};

}  // namespace sonora::plugin_host
