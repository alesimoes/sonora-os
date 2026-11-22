// SPDX-License-Identifier: GPL-3.0-or-later
//
// The POSIX ProcessLauncher (ADR-0332 §2): fork + execve, no shell, pipes
// for the three standard streams, a fresh temporary cwd, byte caps, a time
// limit and the stop ladder (close stdin, SIGINT, SIGTERM, SIGKILL) sent to
// the child's process group, always reaped. The header names no platform
// type; the implementation is built on UNIX only.
#pragma once

#include <cstdint>

#include "sonora/assistant/process_launcher.h"

namespace sonora::assistant {

// Monotonic milliseconds. Injected so a test can make a deadline pass, or a
// cancel arrive, without waiting on the wall clock.
class MonotonicClock {
public:
    virtual ~MonotonicClock() = default;
    virtual std::uint64_t now_ms() = 0;
};

class SteadyClock final : public MonotonicClock {
public:
    std::uint64_t now_ms() override;
};

struct PosixLauncherOptions {
    // Between SIGINT and SIGTERM, and between SIGTERM and SIGKILL.
    std::uint32_t grace_ms = 5000;
    // Longest single poll while the child runs; bounds how late a cancel or
    // a deadline is noticed.
    std::uint32_t poll_slice_ms = 50;
};

class PosixProcessLauncher final : public ProcessLauncher {
public:
    explicit PosixProcessLauncher(MonotonicClock& clock, PosixLauncherOptions options = {});
    ProcessOutcome run(const ProcessSpec& spec, const std::atomic<bool>& cancel) override;

private:
    MonotonicClock& clock_;
    const PosixLauncherOptions options_;
};

}  // namespace sonora::assistant
