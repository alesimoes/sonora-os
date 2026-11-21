// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test and fake-engine seams of the neural Tone Match window: a runner that
// plays a script (progress, then an outcome) instead of spawning the
// analyzer, built over the contract's fake trainer lines and report
// (sonora/analyze/tonematch_neural_fakes.h). Offline only; allocates.
#pragma once

#include <deque>
#include <string>

#include "sonora/analyze/tonematch_neural_fakes.h"
#include "sonora/ui_tone_match/neural_runner.h"

namespace sonora::ui_tone_match {

class FakeNeuralRunner final : public NeuralRunner {
public:
    bool start(const NeuralRequest& r, std::string& error) override {
        last_request = r;
        ++starts;
        if (!start_error.empty()) {
            error = start_error;
            return false;
        }
        cancelled = false;
        return true;
    }
    bool poll(NeuralProgress& progress, NeuralOutcome& out) override {
        if (!steps.empty()) {
            progress = steps.front();
            steps.pop_front();
            return false;
        }
        out = outcome;
        if (cancelled) out.kind = NeuralOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled = true; }

    std::string start_error;
    std::deque<NeuralProgress> steps;  // one per poll, then the outcome
    NeuralOutcome outcome;
    NeuralRequest last_request;
    int starts = 0;
    bool cancelled = false;
};

// The contract's fake trainer lines as the progress a poll sees.
inline std::deque<NeuralProgress> fake_neural_steps(long steps_per_phase = 3) {
    std::deque<NeuralProgress> out;
    for (const std::string& line : analyze::fakes::fake_trainer_lines(steps_per_phase)) {
        NeuralProgress p;
        if (!analyze::parse_progress_line(line, p.last).empty()) continue;
        p.known = true;
        out.push_back(std::move(p));
    }
    return out;
}

inline NeuralOutcome fake_report_outcome(sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated) {
    NeuralOutcome o;
    o.kind = NeuralOutcome::Kind::Report;
    o.has_report = true;
    o.report = analyze::fakes::fake_neural_report(mode);
    return o;
}

}  // namespace sonora::ui_tone_match
