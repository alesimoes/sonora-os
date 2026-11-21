// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the Master Assistant window's tests: a scripted analyzer runner
// (progress, then an outcome, or a cancel) and builders of a valid report
// and of a probed mix file, so a test walks the whole state machine without
// the analyzer, the processors or a file.
#pragma once

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "sonora/ui_master_assistant/master_model.h"
#include "sonora/ui_master_assistant/master_runner.h"

namespace sonora::ui_master::testing {

class FakeRunner final : public MasterRunner {
public:
    bool start_ok = true;
    std::string start_error = "no analyzer";
    std::vector<RunProgress> steps;  // one per poll, then the outcome
    RunOutcome outcome;
    MasterRequest last;
    int starts = 0;
    bool cancelled = false;

    bool start(const MasterRequest& r, std::string& error) override {
        if (!start_ok) {
            error = start_error;
            return false;
        }
        last = r;
        ++starts;
        polled_ = 0;
        cancelled = false;
        return true;
    }
    bool poll(RunProgress& progress, RunOutcome& out) override {
        if (cancelled) {
            out.kind = RunOutcome::Kind::Cancelled;
            return true;
        }
        if (polled_ < steps.size()) {
            progress = steps[polled_++];
            return false;
        }
        out = outcome;
        return true;
    }
    void cancel() override { cancelled = true; }

private:
    std::size_t polled_ = 0;
};

inline analyze::ProposalStep step(const char* plugin, std::vector<analyze::ProposalParam> params) {
    analyze::ProposalStep s;
    s.plugin_id = plugin;
    s.params = std::move(params);
    return s;
}

inline analyze::FeatureResidual residual(const char* value, double distance, double tolerance,
                                         const char* note = "") {
    analyze::FeatureResidual x;
    x.family = "master";
    x.value = value;
    x.distance = distance;
    x.tolerance = tolerance;
    x.verdict = analyze::verdict_for(distance, tolerance);
    x.note = x.verdict == analyze::Verdict::Green ? "" : note;
    return x;
}

// A diagnosis with every band measured and `dev_db` at each (an optional
// override of one band by index), correlation 0.7, side -14 dB.
inline analyze::MasterDiagnosis diagnosis(double lufs, double peak, double dev_db = 0.5, int band = -1,
                                          double band_dev = 0.0) {
    analyze::MasterDiagnosis d;
    d.integrated_lufs = lufs;
    d.max_short_term_lufs = lufs + 3.0;
    d.loudness_range_lu = 9.8;
    d.true_peak_dbtp = peak;
    d.crest_db = 14.2;
    d.plr_db = peak - lufs;
    d.correlation = 0.71;
    d.low_side_db = -14.0;
    for (int i = 0; i < analyze::kThirdOctaveBands; ++i) {
        const auto k = static_cast<std::size_t>(i);
        d.band_valid[k] = true;
        d.deviation_db[k] = i == band ? band_dev : (i % 2 ? dev_db : -dev_db);
        d.band_db[k] = -30.0;
        d.mono_loss_db[k] = 1.0;
    }
    return d;
}

// A chain that lands: Sonora -12 / -2 dBTP, every residual green.
inline analyze::MasterReport matched_report() {
    analyze::MasterReport r;
    r.target = analyze::destination_target(analyze::MasterDestination::Sonora);
    r.before = diagnosis(-18.4, -0.3, 2.0);
    r.after = diagnosis(-12.1, -2.1, 0.4);
    r.after.crest_db = 9.1;
    r.after.quiet_gr_db = 0.4;
    r.proposal.steps = {
        step("eq", {{"bell1_on", 1.0}, {"bell1_freq", 250.0}, {"bell1_gain", -3.5}, {"bell1_q", 2.0}, {"output", 0.0}}),
        step("multiband", {{"bands", 0.0}, {"b1_threshold", -24.0}, {"b1_ratio", 1.8}, {"b2_ratio", 1.0}}),
        step("imager", {{"low_xover", 120.0}, {"width_low", 30.0}, {"width_mid", 100.0}, {"width_high", 100.0}}),
        step("mastering", {{"gain", 6.0}, {"ceiling", -2.0}, {"target_lufs", -12.0}, {"auto_level", 0.0},
                           {"low_gain", 1.2}, {"high_gain", -0.5}, {"sat_mix", 10.0}, {"comp_ratio", 2.0}})};
    r.proposal.residuals = {residual("integrated_lufs", 0.1, 0.5), residual("true_peak", 0.0, 0.1),
                            residual("crest_loss", 5.1, 6.0), residual("quiet_gr", 0.4, 1.0)};
    r.cost.gr_peak_db = 3.1;
    r.cost.gr_average_db = 1.2;
    r.cost.crest_before_db = 14.2;
    r.cost.crest_after_db = 9.1;
    r.cost.lra_before_lu = 9.8;
    r.cost.lra_after_lu = 8.4;
    r.cost.destination_lufs = -14.0;
    r.cost.turn_down_db = 2.0;
    r.matched_ab_gain_db = -1.2;
    r.evaluations = 120;
    return r;
}

// A mix file as the probe reports it: `seconds` long, audible.
inline ui_tone_match::ReferenceInfo mix_file(const char* name, double seconds) {
    ui_tone_match::ReferenceInfo i;
    i.path = std::string("/mix/") + name;
    i.name = name;
    i.ok = true;
    i.length_s = seconds;
    i.sample_rate = 48000.0;
    i.block_energy.assign(static_cast<std::size_t>(seconds / ui_tone_match::kBlockSeconds), 0.01);
    return i;
}

inline RunOutcome report_outcome(analyze::MasterReport r) {
    RunOutcome o;
    o.kind = RunOutcome::Kind::Report;
    o.report = std::move(r);
    return o;
}

}  // namespace sonora::ui_master::testing
