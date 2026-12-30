// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every xrun and disk overrun as a line of text, with when it happened and
// what the engine was doing. Runs on its own thread, so a control thread busy
// opening a session neither delays a line nor loses one.
#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "sonora/dropout_tap.h"

namespace sonora {

// What the control thread is doing, published for the logger thread.
class SessionActivity {
public:
    // Control thread, every tick. `session` identifies the open session: a
    // new value is another session opened.
    void tick(const void* session, uint32_t plugins_loading, uint64_t now_ns) {
        if (session != session_) {
            session_ = session;
            opened_.fetch_add(1, std::memory_order_relaxed);
        }
        loading_.store(plugins_loading, std::memory_order_relaxed);
        tick_ns_.store(now_ns, std::memory_order_relaxed);
    }
    uint32_t opened() const { return opened_.load(std::memory_order_relaxed); }
    uint32_t plugins_loading() const { return loading_.load(std::memory_order_relaxed); }
    uint64_t tick_ns() const { return tick_ns_.load(std::memory_order_relaxed); }

private:
    const void* session_ = nullptr;  // control thread only
    std::atomic<uint32_t> opened_{0};
    std::atomic<uint32_t> loading_{0};
    std::atomic<uint64_t> tick_ns_{0};  // 0: it never ticked
};

struct DropoutCounts {
    uint64_t xruns = 0;
    uint64_t clock_steps = 0;
    uint64_t capture_overruns = 0;   // capture rings full
    uint64_t boundary_overruns = 0;  // take open/close lost
    uint64_t playback_misses = 0;    // disk read too late: silence played
};

struct DropoutLogSources {
    // Called on the logger thread. Unset members are left out of the line.
    std::function<DropoutCounts()> counts;
    std::function<std::string()> wall_time;
    std::function<std::string()> system_load;
    std::function<void(const std::string&)> write;
    const SessionActivity* activity = nullptr;
    uint32_t sample_rate = 48000;
};

class DropoutLogger {
public:
    // A broken device can report thousands: one line a second, with the sum.
    static constexpr uint64_t kLineEveryNs = 1'000'000'000;
    static constexpr uint32_t kPollMs = 20;
    // A backend counts an xrun before the callback that was late has run, so
    // a line waits for that block's stamp.
    static constexpr uint64_t kHoldNs = 100'000'000;

    DropoutLogger(BlockStampTap& tap, DropoutLogSources sources);
    ~DropoutLogger();
    DropoutLogger(const DropoutLogger&) = delete;
    DropoutLogger& operator=(const DropoutLogger&) = delete;

    void start();
    // Writes what is still held back. Call before the backend is deactivated:
    // its counts are read here.
    void stop();
    // One pass, `now_ns` on the steady clock. The thread's; a test's when the
    // thread is not running. `flush` writes now, held back or not.
    void poll(uint64_t now_ns, bool flush = false);

private:
    // One slot per 50 ms: the worst gap of the last second, since a server
    // may report an xrun some periods after the callback that was late.
    static constexpr uint64_t kSlotNs = 50'000'000;
    static constexpr std::size_t kSlots = 20;
    struct Gap {
        uint64_t slot = 0;
        uint64_t ns = 0;
    };

    void drain(uint64_t now_ns);
    void follow_session(uint64_t now_ns);
    void collect(uint64_t now_ns);
    // What was going on when the first dropout of a line was seen.
    std::string context(uint64_t now_ns) const;
    std::string line(uint64_t now_ns) const;
    uint64_t worst_gap_ns(uint64_t now_ns) const;

    BlockStampTap& tap_;
    const DropoutLogSources sources_;
    DropoutCounts sampled_;  // the counters at the last poll
    DropoutCounts held_;     // risen since the last line
    DropoutCounts totals_;   // each counter as it last rose
    bool holding_ = false;
    uint64_t held_since_ns_ = 0;
    std::string held_at_;
    std::string held_context_;
    std::array<Gap, kSlots> gaps_{};
    uint64_t last_stamp_ns_ = 0;
    uint32_t block_ = 0;
    uint64_t said_ns_ = 0;  // 0: no line yet
    uint64_t opened_ns_ = 0;
    uint32_t opened_seen_ = 0;

    std::mutex mutex_;
    std::condition_variable wake_;
    bool quit_ = false;
    std::thread thread_;
};

}  // namespace sonora
