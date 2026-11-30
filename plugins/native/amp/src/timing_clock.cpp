// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/amp_timing_clock.h"

#include <chrono>

#include "sonora/platform/thread_clock.h"

namespace sonora::native::amp {

namespace {

class SystemTimingClock final : public TimingClock {
public:
    bool thread_cpu_ns(std::int64_t* ns) override { return platform::current_thread_cpu_ns(ns); }
    std::int64_t wall_ns() override {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }
};

}  // namespace

std::shared_ptr<TimingClock> system_timing_clock() { return std::make_shared<SystemTimingClock>(); }

}  // namespace sonora::native::amp
