// SPDX-License-Identifier: GPL-3.0-or-later
//
// Scripted ClaudeEngine and ProcessLauncher for tests (ADR-0332 §1,
// ADR-0007 §7). Nothing is spawned and nothing leaves the machine. The fake
// engine answers synchronously inside start(), unless held, so a test can
// cancel a job that is still running without a clock.
#pragma once

#include <atomic>
#include <cstddef>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "sonora/assistant/claude_engine.h"
#include "sonora/assistant/process_launcher.h"

namespace sonora::assistant {

class FakeClaudeEngine final : public ClaudeEngine {
public:
    void set_status(EngineStatus s) { status_ = std::move(s); }

    // The next start() answers with this structured reply (still checked by
    // the request's `accept`, so a malformed one becomes BadReply).
    void reply(std::string json, std::vector<ClaudeProgress> progress = {}) {
        next_ = Script{Unavailable::None, std::move(json), {}, std::move(progress)};
    }
    // The next start() ends with `why` (TimedOut, EngineError, ...).
    void fail(Unavailable why, std::string detail = {}) {
        next_ = Script{why, {}, std::move(detail), {}};
    }
    // The next start() stays running until finish() or cancel().
    void hold() { hold_ = true; }

    EngineStatus probe() override {
        ++probes_;
        return status_;
    }

    ClaudeJobId start(const ClaudeRequest& request, ProgressFn progress, DoneFn done) override {
        requests_.push_back(request);
        if (status_.reason != Unavailable::None) {
            if (done) done(kNoClaudeJob, ClaudeResult{status_.reason, {}, {}});
            return kNoClaudeJob;
        }
        const ClaudeJobId id = ++last_id_;
        running_ = Running{id, request, std::move(progress), std::move(done), next_};
        if (hold_) {
            hold_ = false;
            return id;
        }
        finish();
        return id;
    }

    void cancel(ClaudeJobId job) override {
        if (!running_.id || running_.id != job) return;
        end(ClaudeResult{Unavailable::Cancelled, {}, {}});
    }

    // Ends a held job with its script.
    void finish() {
        if (!running_.id) return;
        for (const ClaudeProgress& p : running_.script.progress)
            if (running_.progress) running_.progress(running_.id, p);
        ClaudeResult r{running_.script.why, {}, running_.script.detail};
        if (r.status == Unavailable::None) {
            if (running_.request.accept && !running_.request.accept(running_.script.json))
                r.status = Unavailable::BadReply;
            else
                r.json = running_.script.json;
        }
        end(std::move(r));
    }

    std::size_t probes() const { return probes_; }
    const std::vector<ClaudeRequest>& requests() const { return requests_; }
    bool running() const { return running_.id != kNoClaudeJob; }

private:
    struct Script {
        Unavailable why = Unavailable::EngineError;
        std::string json;
        std::string detail;
        std::vector<ClaudeProgress> progress;
    };
    struct Running {
        ClaudeJobId id = kNoClaudeJob;
        ClaudeRequest request;
        ProgressFn progress;
        DoneFn done;
        Script script;
    };

    void end(ClaudeResult r) {
        Running job = std::move(running_);
        running_ = Running{};
        if (job.done) job.done(job.id, r);
    }

    EngineStatus status_{true, "2.1.328", true, Unavailable::None};
    Script next_;
    bool hold_ = false;
    Running running_;
    ClaudeJobId last_id_ = kNoClaudeJob;
    std::size_t probes_ = 0;
    std::vector<ClaudeRequest> requests_;
};

// Records every spec it is given and answers from a queue of outcomes.
class FakeProcessLauncher final : public ProcessLauncher {
public:
    void push(ProcessOutcome o) { outcomes_.push_back(std::move(o)); }

    ProcessOutcome run(const ProcessSpec& spec, const std::atomic<bool>& cancel) override {
        specs_.push_back(spec);
        if (cancel.load()) {
            ProcessOutcome o;
            o.end = ProcessEnd::Cancelled;
            return o;
        }
        if (outcomes_.empty()) {
            ProcessOutcome o;
            o.end = ProcessEnd::NotFound;
            return o;
        }
        ProcessOutcome o = std::move(outcomes_.front());
        outcomes_.pop_front();
        return o;
    }

    const std::vector<ProcessSpec>& specs() const { return specs_; }

private:
    std::deque<ProcessOutcome> outcomes_;
    std::vector<ProcessSpec> specs_;
};

}  // namespace sonora::assistant
