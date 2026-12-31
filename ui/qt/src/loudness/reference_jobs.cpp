// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/reference_jobs.h"

#include <utility>

namespace sonora::ui {

ThreadJobRunner::~ThreadJobRunner() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void ThreadJobRunner::run(Job job) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    if (!thread_.joinable()) thread_ = std::thread([this]() { work(); });
    wake_.notify_all();
}

void ThreadJobRunner::work() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this]() { return stopping_.load() || !jobs_.empty(); });
        if (stopping_) return;
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        job(stopping_);
        lock.lock();
    }
}

}  // namespace sonora::ui
