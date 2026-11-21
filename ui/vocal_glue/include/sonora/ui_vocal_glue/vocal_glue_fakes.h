// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test and fake-engine seams of the Vocal Glue window: a runner that plays a
// script instead of spawning the analyzer. Offline only; allocates.
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "sonora/ui_vocal_glue/vocal_glue_job.h"

namespace sonora::ui_vocal_glue {

class FakeVocalGlueRunner final : public VocalGlueRunner {
public:
    bool start(const JobRequest& r, std::string& error) override {
        last_request = r;
        requests.push_back(r);
        ++starts;
        if (!start_error.empty()) {
            error = start_error;
            return false;
        }
        cancelled = false;
        return true;
    }
    bool poll(JobProgress& progress, JobOutcome& out) override {
        if (!steps.empty()) {
            progress = steps.front();
            steps.pop_front();
            return false;
        }
        out = outcome;
        if (cancelled) out.kind = JobOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled = true; }

    std::string start_error;
    std::deque<JobProgress> steps;  // one per poll, then the outcome
    JobOutcome outcome;
    JobRequest last_request;
    std::vector<JobRequest> requests;
    int starts = 0;
    bool cancelled = false;
};

}  // namespace sonora::ui_vocal_glue
