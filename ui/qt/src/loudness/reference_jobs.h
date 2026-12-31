// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a reference file is analysed: injected, so the library's tests run
// the job where they stand.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace sonora::ui {

class JobRunner {
public:
    using Job = std::function<void(const std::atomic<bool>& cancel)>;
    virtual ~JobRunner() = default;
    virtual void run(Job job) = 0;
};

// One thread, one job at a time, started by the first. Destroying it cancels
// the job in hand, drops the rest and joins.
class ThreadJobRunner final : public JobRunner {
public:
    ~ThreadJobRunner() override;
    void run(Job job) override;

private:
    void work();

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
};

}  // namespace sonora::ui
