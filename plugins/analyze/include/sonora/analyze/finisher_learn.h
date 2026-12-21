// SPDX-License-Identifier: GPL-3.0-or-later
//
// Learn's measuring half (ADR-0356 section 13; plan finisher.role_rack S3).
// The pure resolve and the parameter writes live in plugins/native/finisher
// (sonora/finisher/modern/learn.h), which must not see the report type: the
// dependency runs analyze -> native. This is the adapter between them:
//
//   audio region --RoleProfiler (injected, layer 1)--> report
//   report --validator--> LearnInput --resolve--> LearnResult
//
// It allocates and measures, so it runs on the editor's worker or the
// agent's thread, never in process(). A report the validator refuses, of
// the wrong kind or with the wrong tone bands is rejected whole; nothing is
// guessed. The result is applied by finisher::modern::apply(), which is
// where Classic instances are refused.
#pragma once

#include <string>

#include "sonora/analyze/measure/role_profile.h"
#include "sonora/finisher/modern/learn.h"

namespace sonora::analyze {

// The report's tone bands and 1/6-octave levels as Learn's input. Refuses a
// report that fails the schema validator, is not a role profile or compare,
// or whose tone bands are not the six of measure_grid.h.
bool learn_input_from_report(const measure::MeasureReport& report, finisher::modern::LearnInput& out,
                             std::string& error);

class FinisherLearn {
public:
    // The profiler is borrowed and must outlive this.
    explicit FinisherLearn(measure::RoleProfiler& profiler) : profiler_(profiler) {}

    // Measures `request` (raw strip, optional finished target, mix), then
    // resolves against the profile's modern block. `report` (optional)
    // receives the layer-1 report the result came from, for "what Learn
    // moved". Deterministic: the same request and profile give the same
    // result, and the bias is absolute, so Learn twice is Learn once.
    bool run(const measure::RoleProfileRequest& request, const finisher::modern::ModernTonal& profile,
             finisher::modern::LearnResult& out, measure::MeasureReport* report, std::string& error);

private:
    measure::RoleProfiler& profiler_;
};

}  // namespace sonora::analyze
