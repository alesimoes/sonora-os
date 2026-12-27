// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/exit_watchdog.h"

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

namespace sonora {

namespace {

[[noreturn]] void leave(const char* message) {
    // write() and _exit() only: the thread it interrupts may hold any
    // lock, stdio's included.
    const ssize_t ignored = ::write(STDERR_FILENO, message, std::strlen(message));
    (void)ignored;
    ::_exit(1);
}

}  // namespace

struct StepWatchdog::Impl {
    std::mutex mutex;
    std::condition_variable over;
    bool done = false;
    std::thread thread;
};

StepWatchdog::StepWatchdog(unsigned seconds, const char* message) : impl_(new Impl) {
    impl_->thread = std::thread([this, seconds, message] {
        std::unique_lock<std::mutex> lock(impl_->mutex);
        if (!impl_->over.wait_for(lock, std::chrono::seconds(seconds),
                                  [this] { return impl_->done; })) {
            leave(message);
        }
    });
}

StepWatchdog::~StepWatchdog() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->done = true;
    }
    impl_->over.notify_one();
    impl_->thread.join();
}

void arm_exit_watchdog(unsigned seconds, const char* message) {
    static std::atomic<bool> armed{false};
    if (armed.exchange(true)) return;
    std::thread([seconds, message] {
        std::this_thread::sleep_for(std::chrono::seconds(seconds));
        leave(message);
    }).detach();
}

}  // namespace sonora
