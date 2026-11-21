// SPDX-License-Identifier: GPL-3.0-or-later
//
// ClaudeCodeCliEngine (ADR-0332 §1-2): job bookkeeping and the hand-off to
// the launcher. Parsing lives in claude_cli_reply.cpp.
#include <thread>
#include <utility>

#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/claude_command.h"

namespace sonora::assistant {

struct ThreadJobRunner::Worker {
    std::thread thread;
    std::atomic<bool> done{false};
};

ThreadJobRunner::ThreadJobRunner() = default;

ThreadJobRunner::~ThreadJobRunner() {
    std::vector<std::unique_ptr<Worker>> workers;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        workers.swap(workers_);
    }
    for (auto& w : workers)
        if (w->thread.joinable()) w->thread.join();
}

void ThreadJobRunner::post(std::function<void()> job) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = workers_.begin(); it != workers_.end();) {
        if ((*it)->done.load()) {
            (*it)->thread.join();
            it = workers_.erase(it);
        } else {
            ++it;
        }
    }
    auto worker = std::make_unique<Worker>();
    Worker* w = worker.get();
    worker->thread = std::thread([w, job = std::move(job)] {
        job();
        w->done.store(true);
    });
    workers_.push_back(std::move(worker));
}

ClaudeCodeCliEngine::ClaudeCodeCliEngine(ProcessLauncher& launcher, JobRunner& runner,
                                         std::vector<std::string> inherited_env)
    : launcher_(launcher), runner_(runner), inherited_env_(std::move(inherited_env)) {}

ClaudeCodeCliEngine::~ClaudeCodeCliEngine() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (auto& job : jobs_) job.second.cancel->store(true);
    const std::thread::id self = std::this_thread::get_id();
    idle_.wait(lock, [this, self] {
        for (const auto& job : jobs_)
            if (job.second.in_done != self) return false;
        return true;
    });
    alive_->store(false);
}

EngineStatus ClaudeCodeCliEngine::probe() {
    ProcessSpec spec;
    spec.env = build_claude_env(inherited_env_);
    spec.fresh_temp_cwd = true;
    spec.max_output_bytes = kClaudeProbeMaxOutputBytes;
    spec.time_limit_ms = kClaudeProbeTimeLimitMs;
    const std::atomic<bool> never{false};

    spec.argv = {kClaudeExecutable, "--version"};
    const ProcessOutcome version = launcher_.run(spec, never);
    const EngineStatus first = claude_status_from_probe(version, nullptr);
    if (!first.installed || first.reason == Unavailable::NotInstalled) return first;

    spec.argv = {kClaudeExecutable, "auth", "status", "--json"};
    const ProcessOutcome auth = launcher_.run(spec, never);
    return claude_status_from_probe(version, &auth);
}

ClaudeJobId ClaudeCodeCliEngine::start(const ClaudeRequest& request, ProgressFn progress,
                                       DoneFn done) {
    ProcessSpec spec;
    std::string error;
    // Tool calls are only checked in stream-json's events (system/init,
    // tool_use); a single json document hides them, so tools need streaming.
    if (!request.mcp_config.empty() && !request.stream) {
        if (done)
            done(kNoClaudeJob, ClaudeResult{Unavailable::EngineError, {},
                                            "a request with tools must use stream-json"});
        return kNoClaudeJob;
    }
    if (!build_claude_process(request, inherited_env_, spec, error)) {
        if (done) done(kNoClaudeJob, ClaudeResult{Unavailable::EngineError, {}, error});
        return kNoClaudeJob;
    }
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    ClaudeJobId id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        id = ++last_id_;
        jobs_.emplace(id, Job{cancel, {}});
    }
    runner_.post([this, id, spec = std::move(spec), request, progress = std::move(progress),
                  done = std::move(done), cancel] {
        run_job(id, spec, request, progress, done, cancel);
    });
    return id;
}

void ClaudeCodeCliEngine::cancel(ClaudeJobId job) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = jobs_.find(job);
    if (it != jobs_.end()) it->second.cancel->store(true);
}

void ClaudeCodeCliEngine::run_job(ClaudeJobId id, const ProcessSpec& spec,
                                  const ClaudeRequest& request, const ProgressFn& progress,
                                  const DoneFn& done,
                                  const std::shared_ptr<std::atomic<bool>>& cancel) {
    ClaudeResult result;
    if (cancel->load()) {
        result.status = Unavailable::Cancelled;
    } else {
        const ProcessOutcome outcome = launcher_.run(spec, *cancel);
        result = claude_result_from_outcome(outcome, request, [&](const ClaudeProgress& p) {
            if (progress) progress(id, p);
        });
        // A cancel that raced the child's own exit still reads as the
        // operator's choice: they asked to stop, so no reply is applied.
        if (cancel->load() && result.status == Unavailable::None)
            result = ClaudeResult{Unavailable::Cancelled, {}, {}};
    }
    // `done` may destroy the engine (a caller dropping its assistant on the
    // last answer). The destructor does not wait for a job whose `done` runs
    // on its own thread, and `alive` says whether `this` still exists after.
    const std::shared_ptr<std::atomic<bool>> alive = alive_;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.at(id).in_done = std::this_thread::get_id();
    }
    if (done) done(id, result);
    if (alive->load()) finish_job(id);
}

void ClaudeCodeCliEngine::finish_job(ClaudeJobId id) {
    std::lock_guard<std::mutex> lock(mutex_);
    jobs_.erase(id);
    idle_.notify_all();
}

}  // namespace sonora::assistant
