// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's analysis cache (ADR-0307 §4): the last pass of
// analyse_session() (ADR-0045) and the worker that makes the next one. A
// reply never waits for a measurement: the control thread asks for one and
// reads whatever finished pass there is.
//
// Never on the audio thread: the worker reads whole files, and the cache is
// guarded by a mutex the control thread takes.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "sonora/mix_planner.h"
#include "sonora/model/model.h"

namespace sonora {

struct MeasuredMix {
    std::uint64_t revision = 0;   // of the snapshot measured
    MixAnalysis analysis;
};

class MixAnalysisRunner {
public:
    virtual ~MixAnalysisRunner() = default;
    // Starts a pass over `at` unless one is running. Returns at once.
    virtual void request(const model::Snapshot& at, const std::string& session_dir) = 0;
    // The last finished pass, or null.
    virtual std::shared_ptr<const MeasuredMix> latest() = 0;
    virtual bool running() = 0;
    // A session opened: the running pass is stopped and the cache dropped.
    virtual void reset() = 0;
};

// One std::thread at a time; a finished one is joined by the next request,
// by reset() or by the destructor.
class ThreadedMixAnalysis : public MixAnalysisRunner {
public:
    ThreadedMixAnalysis() = default;
    ~ThreadedMixAnalysis() override;
    ThreadedMixAnalysis(const ThreadedMixAnalysis&) = delete;
    ThreadedMixAnalysis& operator=(const ThreadedMixAnalysis&) = delete;

    void request(const model::Snapshot& at, const std::string& session_dir) override;
    std::shared_ptr<const MeasuredMix> latest() override;
    bool running() override { return busy_.load(std::memory_order_acquire); }
    void reset() override;

private:
    void stop_worker();

    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_{false};
    std::mutex mutex_;
    std::shared_ptr<const MeasuredMix> latest_;
    // Bumped by reset(): a pass started before it never publishes.
    std::uint64_t generation_ = 0;
};

}  // namespace sonora
