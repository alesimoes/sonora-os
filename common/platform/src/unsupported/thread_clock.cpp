// SPDX-License-Identifier: GPL-3.0-or-later
// Lets a neutral build link. It is not a port (ADR-0008). Windows is here on
// purpose: GetThreadTimes advances per scheduler tick (about 15.6 ms), far
// coarser than a 128-sample block, and QueryThreadCycleTime counts cycles at
// an unspecified rate; either would time a block as free. Callers fall back
// to a wall clock and report it.
#include "sonora/platform/thread_clock.h"

namespace sonora::platform {

bool current_thread_cpu_ns(std::int64_t*) noexcept { return false; }

}  // namespace sonora::platform
