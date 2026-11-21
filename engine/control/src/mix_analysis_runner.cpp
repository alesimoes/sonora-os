// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/mix_analysis_runner.h"

#include <utility>

namespace sonora {

ThreadedMixAnalysis::~ThreadedMixAnalysis() { stop_worker(); }

void ThreadedMixAnalysis::stop_worker() {
    cancel_.store(true, std::memory_order_release);
    if (worker_.joinable()) worker_.join();
    cancel_.store(false, std::memory_order_release);
}

void ThreadedMixAnalysis::request(const model::Snapshot& at, const std::string& session_dir) {
    if (busy_.load(std::memory_order_acquire)) return;
    // Finished, so this join does not wait.
    if (worker_.joinable()) worker_.join();
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        generation = generation_;
    }
    busy_.store(true, std::memory_order_release);
    // The snapshot is a value: its edit and pool are shared, immutable.
    worker_ = std::thread([this, at, session_dir, generation] {
        auto measured = std::make_shared<MeasuredMix>();
        measured->revision = at.revision;
        AnalysisHooks hooks;
        hooks.cancel = &cancel_;
        std::string error;
        if (analyse_session(at, session_dir, hooks, measured->analysis, error)) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (generation == generation_) latest_ = std::move(measured);
        }
        busy_.store(false, std::memory_order_release);
    });
}

std::shared_ptr<const MeasuredMix> ThreadedMixAnalysis::latest() {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_;
}

void ThreadedMixAnalysis::reset() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++generation_;
        latest_.reset();
    }
    stop_worker();
}

}  // namespace sonora
