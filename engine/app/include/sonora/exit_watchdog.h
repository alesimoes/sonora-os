// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>

namespace sonora {

// Bounds the rest of the process's life. After `seconds`, unless it has
// exited by then, writes `message` to stderr and ends with _exit(1),
// running no destructors. For teardown that can block on a wedged audio
// server once the take is already closed. Only the first call counts.
// `message` must outlive the process (a string literal).
void arm_exit_watchdog(unsigned seconds, const char* message);

// The same for one step of a process that carries on: the destructor disarms
// it. For letting go of a dead stream, which can block as the exit's
// teardown can; whoever supervises the engine then starts it again.
class StepWatchdog {
public:
    StepWatchdog(unsigned seconds, const char* message);
    ~StepWatchdog();
    StepWatchdog(const StepWatchdog&) = delete;
    StepWatchdog& operator=(const StepWatchdog&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace sonora
