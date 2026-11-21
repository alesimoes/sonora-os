// SPDX-License-Identifier: GPL-3.0-or-later
//
// ClaudeCodeCliEngine: the one real ClaudeEngine (ADR-0332 §1-2). It runs the
// operator's own `claude -p` through a ProcessLauncher, on worker threads a
// JobRunner provides, and turns what the CLI printed into a ClaudeResult.
// Neutral code: no platform header; the POSIX launcher is an edge
// (posix_process_launcher.h). It never logs the prompt, the reply or the
// CLI's output: they reach only the caller's callbacks.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sonora/assistant/claude_engine.h"
#include "sonora/assistant/process_launcher.h"

namespace sonora::assistant {

// Where a job's blocking launcher call runs. Injected so a test can hold a
// job (and cancel it) without a thread or a clock.
class JobRunner {
public:
    virtual ~JobRunner() = default;
    // Runs `job` once, later, off the caller's thread. Every posted job must
    // eventually run: the engine's destructor waits for its jobs to end.
    virtual void post(std::function<void()> job) = 0;
};

// One thread per job, joined when the runner is destroyed (and finished ones
// on the next post). Requests are rare and long; a pool buys nothing.
class ThreadJobRunner final : public JobRunner {
public:
    ThreadJobRunner();
    ThreadJobRunner(const ThreadJobRunner&) = delete;
    ThreadJobRunner& operator=(const ThreadJobRunner&) = delete;
    ~ThreadJobRunner() override;
    void post(std::function<void()> job) override;

private:
    struct Worker;
    std::mutex mutex_;
    std::vector<std::unique_ptr<Worker>> workers_;
};

// Limits of probe()'s two quick commands; they spend no tokens.
constexpr std::uint32_t kClaudeProbeTimeLimitMs = 15 * 1000;
constexpr std::size_t kClaudeProbeMaxOutputBytes = 64 * 1024;

class ClaudeCodeCliEngine final : public ClaudeEngine {
public:
    // `inherited_env` is the environment the child starts from ("NAME=value");
    // build_claude_env() scrubs it. Passed in so the engine reads no global.
    ClaudeCodeCliEngine(ProcessLauncher& launcher, JobRunner& runner,
                        std::vector<std::string> inherited_env);
    ClaudeCodeCliEngine(const ClaudeCodeCliEngine&) = delete;
    ClaudeCodeCliEngine& operator=(const ClaudeCodeCliEngine&) = delete;
    // Cancels every running job and waits until each has called `done`; a
    // `done` may destroy the engine (that job is not waited for).
    ~ClaudeCodeCliEngine() override;

    // Blocks the caller for up to two short child runs: call it on a worker.
    EngineStatus probe() override;
    ClaudeJobId start(const ClaudeRequest& request, ProgressFn progress, DoneFn done) override;
    void cancel(ClaudeJobId job) override;

private:
    void run_job(ClaudeJobId id, const ProcessSpec& spec, const ClaudeRequest& request,
                 const ProgressFn& progress, const DoneFn& done,
                 const std::shared_ptr<std::atomic<bool>>& cancel);
    void finish_job(ClaudeJobId id);

    ProcessLauncher& launcher_;
    JobRunner& runner_;
    const std::vector<std::string> inherited_env_;

    std::mutex mutex_;
    std::condition_variable idle_;
    struct Job {
        std::shared_ptr<std::atomic<bool>> cancel;
        std::thread::id in_done;  // the thread running its `done`, once it does
    };
    std::map<ClaudeJobId, Job> jobs_;
    ClaudeJobId last_id_ = kNoClaudeJob;
    const std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
};

// The pure halves, public so tests pin them without a launcher.

// `claude --version` and `claude auth status --json` outcomes -> status.
EngineStatus claude_status_from_probe(const ProcessOutcome& version,
                                      const ProcessOutcome* auth_status);

// A finished request's outcome -> result. Progress events found in
// stream-json output are reported through `progress` (may be null).
ClaudeResult claude_result_from_outcome(
    const ProcessOutcome& outcome, const ClaudeRequest& request,
    const std::function<void(const ClaudeProgress&)>& progress);

}  // namespace sonora::assistant
