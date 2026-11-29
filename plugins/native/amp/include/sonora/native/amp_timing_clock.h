// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clocks the amp times a capture with at load (ADR-0011 §3.5 class E).
// The bar is a capture's cost, so the timing reads the loading thread's own
// CPU time: a wall clock also counts the time the thread was preempted
// (parallel ctest, other containers), which refused small captures on a
// loaded machine. A wall clock is the fallback where the platform has no
// per-thread CPU clock, and Status::cpu_timed says which one was used.
// An interface so a test can inject preemption and cost deterministically.
#pragma once

#include <cstdint>
#include <memory>

namespace sonora::native::amp {

class TimingClock {
public:
    virtual ~TimingClock() = default;
    // The calling thread's CPU time in ns; false when there is none.
    virtual bool thread_cpu_ns(std::int64_t* ns) = 0;
    // A monotonic wall clock in ns.
    virtual std::int64_t wall_ns() = 0;
};

// The thread's CPU clock from common/platform and std::chrono::steady_clock.
std::shared_ptr<TimingClock> system_timing_clock();

}  // namespace sonora::native::amp
