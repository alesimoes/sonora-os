// SPDX-License-Identifier: GPL-3.0-or-later
//
// A scripted analyser for the model's and the controller's tests. Header
// only; production code never includes it.
#pragma once

#include <vector>

#include "sonora/ui_guitar_rebuild/rebuild_runner.h"

namespace sonora::ui_guitar_rebuild {

class FakeRebuildRunner final : public RebuildRunner {
public:
    std::vector<RunProgress> steps;   // one per poll, then the outcome
    RunOutcome outcome;
    bool fail_to_start = false;
    RebuildRequest last_request;
    int starts = 0, cancels = 0;

    bool start(const RebuildRequest& r, std::string& error) override {
        if (fail_to_start) {
            error = "could not start the analyser";
            return false;
        }
        last_request = r;
        ++starts;
        next_ = 0;
        cancelled_ = false;
        return true;
    }
    bool poll(RunProgress& progress, RunOutcome& out) override {
        if (cancelled_) {
            out = RunOutcome{};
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

}  // namespace sonora::ui_guitar_rebuild
