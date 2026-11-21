// SPDX-License-Identifier: GPL-3.0-or-later
//
// Scripted stand-ins for the analyzer process and the offline track render,
// so the model, the controller and their tests run no real analysis. Header
// only; production code never includes it.
#pragma once

#include <deque>
#include <map>
#include <string>
#include <vector>

#include "sonora/ui_mix_balance/mix_balance_runner.h"

namespace sonora::ui_mix_balance {

class FakeMixRunner final : public MixRunner {
public:
    std::vector<RunProgress> steps;  // one per poll, then the outcome
    RunOutcome outcome;
    bool fail_to_start = false;
    MixRequest last_request;
    int cancels = 0;

    bool start(const MixRequest& r, std::string& error) override {
        if (fail_to_start) {
            error = "could not start the analyzer";
            return false;
        }
        last_request = r;
        next_ = 0;
        return true;
    }
    bool poll(RunProgress& progress, RunOutcome& out) override {
        if (cancelled_) {
            out.kind = RunOutcome::Kind::Cancelled;
            return true;
        }
        if (next_ < steps.size()) {
            progress = steps[next_++];
            return false;
        }
        out = outcome;
        return true;
    }
    void cancel() override {
        ++cancels;
        cancelled_ = true;
    }

private:
    std::size_t next_ = 0;
    bool cancelled_ = false;
};

class FakeTrackRenderer final : public TrackRenderer {
public:
    int polls_before_done = 1;
    bool fail = false;
    std::vector<std::string> asked;
    int cancels = 0;

    bool start(const std::vector<std::string>& ids, std::string&) override {
        asked = ids;
        polled_ = 0;
        return true;
    }
    Status poll(std::map<std::string, std::string>& files, std::string& error) override {
        if (cancels) return Status::Cancelled;
        if (polled_++ < polls_before_done) return Status::Running;
        if (fail) {
            error = "the render ran out of disk space";
            return Status::Failed;
        }
        for (const auto& id : asked) files[id] = "/render/track-" + id + ".wav";
        return Status::Done;
    }
    void cancel() override { ++cancels; }

private:
    int polled_ = 0;
};

}  // namespace sonora::ui_mix_balance
