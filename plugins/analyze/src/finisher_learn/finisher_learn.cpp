// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/finisher_learn.h"

#include <cstring>
#include <utility>

#include "sonora/analyze/measure/measure_grid.h"

namespace sonora::analyze {

bool learn_input_from_report(const measure::MeasureReport& report, finisher::modern::LearnInput& out,
                             std::string& error) {
    // The validator is the contract: a struct built by hand that breaks it
    // is as unfit as a document read from disk.
    if (!measure::validate(measure::to_json(report), error)) return false;
    if (report.kind == measure::ReportKind::Measure) {
        error = "learn: a plain measure has no target to adapt to (need a role profile or compare)";
        return false;
    }
    if (report.tone.size() != measure::kToneBandCount) {
        error = "learn: the report has no tone bands";
        return false;
    }
    finisher::modern::LearnInput in;
    in.tolerance_db = report.tolerances.tone_band_db;
    for (std::size_t i = 0; i < measure::kToneBandCount; ++i) {
        const measure::BroadBand& g = measure::kToneBands[i];
        if (report.tone[i].name != g.name) {
            error = "learn: tone band " + std::to_string(i) + " is not '" + g.name + "'";
            return false;
        }
        in.tone[i] = {g.lo_hz, g.hi_hz, report.tone[i].delta_db, report.tone[i].cut_here};
    }
    in.spectrum.reserve(report.bands.size());
    for (const measure::Band& b : report.bands) in.spectrum.push_back({b.center_hz, b.level_db});
    out = std::move(in);
    return true;
}

bool FinisherLearn::run(const measure::RoleProfileRequest& request, const finisher::modern::ModernTonal& profile,
                        finisher::modern::LearnResult& out, measure::MeasureReport* report, std::string& error) {
    measure::MeasureReport r;
    if (!profiler_.profile(request, r, error)) {
        if (error.empty()) error = "learn: the measurement failed";
        return false;
    }
    finisher::modern::LearnInput in;
    if (!learn_input_from_report(r, in, error)) return false;
    if (!finisher::modern::resolve(profile, in, out, error)) return false;
    if (report != nullptr) *report = std::move(r);
    return true;
}

}  // namespace sonora::analyze
