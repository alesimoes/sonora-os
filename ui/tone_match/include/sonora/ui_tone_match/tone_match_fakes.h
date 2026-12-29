// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test and fake-engine seams of the Tone Match window: a runner that plays a
// script instead of spawning the analyzer, and a report builder over the
// contract's guitar profile. Offline only; allocates.
#pragma once

#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "sonora/ui_tone_match/tone_match_runner.h"

namespace sonora::ui_tone_match {

class FakeToneMatchRunner final : public ToneMatchRunner {
public:
    bool start(const ToneMatchRequest& r, std::string& error) override {
        last_request = r;
        ++starts;
        if (!start_error.empty()) {
            error = start_error;
            return false;
        }
        cancelled = false;
        return true;
    }
    bool poll(RunProgress& progress, RunOutcome& out) override {
        if (!steps.empty()) {
            progress = steps.front();
            steps.pop_front();
            return false;
        }
        out = outcome;
        if (cancelled) out.kind = RunOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled = true; }

    std::string start_error;
    std::deque<RunProgress> steps;  // one per poll, then the outcome
    RunOutcome outcome;
    ToneMatchRequest last_request;
    int starts = 0;
    bool cancelled = false;
};

// A residual row for `family.value` with the verdict its numbers give.
inline analyze::FeatureResidual make_residual(const std::string& family, const std::string& value,
                                              double distance, double tolerance, const std::string& note = {}) {
    analyze::FeatureResidual r;
    r.family = family;
    r.value = value;
    r.distance = distance;
    r.tolerance = tolerance;
    r.verdict = analyze::verdict_for(distance, tolerance);
    r.note = note;
    return r;
}

// All ten guitar rows, each at `ratio` x its tolerance.
inline std::vector<analyze::FeatureResidual> guitar_residuals(double ratio) {
    std::vector<analyze::FeatureResidual> out;
    for (const auto& t : analyze::guitar_tolerances())
        out.push_back(make_residual(t.family, t.value, ratio * t.tolerance, t.tolerance));
    return out;
}

// The proposal of ADR-0309: eq, saturator, amp?, cab?, eq. `with_amp` puts
// the amp and cab steps in.
inline analyze::ChainProposal guitar_proposal(bool with_amp) {
    using analyze::ProposalStep;
    analyze::ChainProposal p;
    auto eq = [](double g1, double g2) {
        ProposalStep s;
        s.plugin_id = "eq";
        s.params = {{"bell1_freq", 250.0}, {"bell1_gain", g1}, {"bell2_freq", 3200.0}, {"bell2_gain", g2}};
        return s;
    };
    p.steps.push_back(eq(2.0, -1.0));
    ProposalStep sat;
    sat.plugin_id = "saturator";
    sat.params = {{"drive", 18.0}, {"shape", 1.0}, {"mode", 0.0}, {"focus", 2400.0}, {"tone", 1.5}};
    p.steps.push_back(sat);
    if (with_amp) {
        ProposalStep amp;
        amp.plugin_id = "amp";
        amp.params = {{"input", 3.0}};
        amp.capture_id = "capture-a";
        p.steps.push_back(amp);
        ProposalStep cab;
        cab.plugin_id = "amp";
        cab.params = {{"head_on", 0.0}, {"cab_box", 1.0}};
        cab.ir_id = "ir-a";
        p.steps.push_back(cab);
    }
    p.steps.push_back(eq(-3.5, 1.0));
    return p;
}

// A report over `guitar_proposal` whose residuals are `residuals`.
inline analyze::TonematchReport make_report(const std::vector<analyze::FeatureResidual>& residuals,
                                            bool with_amp, bool stopped_at_budget = false) {
    analyze::TonematchReport r;
    r.reference = "reference.wav";
    r.region_start_s = 5.0;
    r.region_end_s = 25.0;
    r.captures_installed = with_amp;
    r.evaluations = stopped_at_budget ? 400 : 132;
    r.budget = 400;
    r.stopped_at_budget = stopped_at_budget;
    if (!with_amp) r.message = analyze::kNoCapturesMessage;
    r.reference_features = analyze::make_feature_set(analyze::guitar_profile().families);
    r.result_features = r.reference_features;
    r.proposal = guitar_proposal(with_amp);
    r.proposal.residuals = residuals;
    return r;
}

}  // namespace sonora::ui_tone_match
