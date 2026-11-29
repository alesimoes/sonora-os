// SPDX-License-Identifier: GPL-3.0-or-later
//
// The calling thread's own CPU time, for timing a piece of work by what it
// costs rather than by how long the thread waited to run it (a wall clock
// counts every preemption). Unlike thread_cpu.h it neither allocates nor
// reads the filesystem; it is still not for the real-time path.
#pragma once

#include <cstdint>

namespace sonora::platform {

// User + system CPU time of the calling thread in nanoseconds. False, with
// *ns untouched, where the platform has no per-thread clock of usable
// resolution: the caller then falls back to a wall clock and says so.
bool current_thread_cpu_ns(std::int64_t* ns) noexcept;

}  // namespace sonora::platform
