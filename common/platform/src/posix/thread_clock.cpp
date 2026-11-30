// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/platform/thread_clock.h"

#include <time.h>

namespace sonora::platform {

// CLOCK_THREAD_CPUTIME_ID (POSIX.1-2001 TMR/TCT): nanosecond resolution on
// Linux, and it does not advance while the thread is preempted.
bool current_thread_cpu_ns(std::int64_t* ns) noexcept {
    timespec ts{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return false;
    *ns = static_cast<std::int64_t>(ts.tv_sec) * 1000000000 + static_cast<std::int64_t>(ts.tv_nsec);
    return true;
}

}  // namespace sonora::platform
