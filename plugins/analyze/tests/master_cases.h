// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Master Assistant's end-to-end tests share (test_master_search.cpp,
// test_master_search_bar.cpp): a silent progress, the searcher with workers,
// one case = one synthetic mix through the whole pipeline with the real
// processors and BOTH first guesses (the rule table is loaded, as the command
// does), and the checks every successful case must hold.
#pragma once

#include <chrono>
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>
#include <thread>

#include "master_excerpt.h"
#include "master_pipeline.h"
#include "master_renderer.h"
#include "master_searcher.h"
#include "master_space.h"
#include "master_synth.h"
#include "sonora/analyze/master_report.h"
#include "sonora/analyze/mastering_rules.h"

namespace sonora::analyze::mtest {

namespace mst = sonora::analyze::master;

// ADR-0046's table, loaded once from the shipped data file.
inline const MasteringRules& rule_table() {
    static const MasteringRules rules = [] {
        MasteringRules r;
        std::ifstream f(RULES_PATH);
        std::stringstream ss;
        ss << f.rdbuf();
        std::string err;
        check(parse_mastering_rules(ss.str(), r, err), "the rule table loads: " + err);
        return r;
    }();
    return rules;
}

class Silent final : public SearchProgress {
public:
    void on_evaluation(int, int, double, const std::vector<FeatureResidual>&) override { ++calls; }
    bool cancelled() const override { return stop_after > 0 && calls >= stop_after; }
    int calls = 0;
    int stop_after = 0;
};

// Workers rendering a generation: the report must not depend on the number.
inline int g_workers = 4;

inline mst::CmaMasterSearcher make_searcher() {
    return mst::CmaMasterSearcher([] { return std::unique_ptr<MasterRenderer>(new mst::NativeMasterRenderer()); },
                                  [] { return std::unique_ptr<MasterMeasurer>(new mst::MasterAnalyser()); }, g_workers);
}

struct Case {
    std::string name;
    StereoBuffer song;
    mst::MasterRunOptions options;
    MasterReport report;
    bool ok = false;
    double seconds = 0.0;
};

inline Case run_case(const std::string& name, const MixSpec& spec, LoudnessTarget target, double loud_s = 10.0,
              double quiet_s = 5.0) {
    Case c;
    c.name = name;
    c.song = make_mix(spec);
    c.options.target = target;
    c.options.curve = mst::sonora_curve();
    c.options.rules = &rule_table();
    c.options.budget = quick() ? kMasterSearchBudgetQuick : 120;
    c.options.loud_excerpt_s = loud_s;
    c.options.quiet_excerpt_s = quiet_s;
    mst::NativeMasterRenderer renderer;
    mst::MasterAnalyser measurer;
    mst::CmaMasterSearcher searcher = make_searcher();
    Silent progress;
    bool cancelled = false;
    std::string err;
    const auto t0 = std::chrono::steady_clock::now();
    c.ok = mst::run_master(c.song, c.options, renderer, measurer, searcher, progress, c.report, cancelled, err);
    c.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    check(c.ok && !cancelled, name + ": the run succeeds: " + err);
    return c;
}

inline const FeatureResidual* row(const MasterReport& r, const char* value) {
    for (const auto& x : r.proposal.residuals)
        if (x.value == value) return &x;
    return nullptr;
}

inline double worst_core(const MasterDiagnosis& d) {
    double w = 0.0;
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (d.band_valid[i] && band_is_core(i)) w = std::max(w, std::fabs(d.deviation_db[i]));
    return w;
}

inline void print(const Case& c) {
    const MasterReport& r = c.report;
    std::printf(
        "master %-22s %5.1fs  LUFS %6.1f -> %6.1f (target %.0f)  TP %5.2f (ceiling %.0f)  crest %5.1f -> %5.1f  GR %4.1f/%4.1f  "
        "core %4.2f  rms %4.2f  quietGR %4.2f  corr %5.2f -> %5.2f  evals %3d%s%s\n",
        c.name.c_str(), c.seconds, r.before.integrated_lufs, r.after.integrated_lufs, r.target.lufs, r.after.true_peak_dbtp,
        r.target.ceiling_dbtp, r.cost.crest_before_db, r.cost.crest_after_db, r.cost.gr_peak_db, r.cost.gr_average_db,
        worst_core(r.after), row(r, "band_rms") ? row(r, "band_rms")->distance : -1.0, r.after.quiet_gr_db,
        r.before.correlation, r.after.correlation, r.evaluations, r.stopped_at_budget ? "  budget" : "",
        r.fix_in_mix ? "  fix-in-mix" : "");
    std::printf("    before: TP %.2f dBTP, PLR %.1f dB, LRA %.1f LU, side(low) %.1f dB\n", r.before.true_peak_dbtp, r.before.plr_db,
                r.before.loudness_range_lu, r.before.low_side_db);
    for (const auto& st : r.proposal.steps) {
        std::printf("    chain %s:", st.plugin_id.c_str());
        for (const auto& q : st.params)
            if (q.id != "target_lufs" && q.id != "auto_level" && q.id != "latency") std::printf(" %s=%.2f", q.id.c_str(), q.value);
        std::printf("\n");
    }
    for (const auto& x : r.proposal.residuals)
        if (x.verdict != Verdict::Green) std::printf("    %-16s %s  %.2f of %.2f  %s\n", x.value.c_str(), verdict_name(x.verdict), x.distance, x.tolerance, x.note.c_str());
}

// What every successful case must hold, whatever else it does.
inline void common_checks(const Case& c) {
    const MasterReport& r = c.report;
    std::string why;
    check(master_report_valid(r, why), c.name + ": the report is valid: " + why);
    check(r.after.true_peak_dbtp <= r.target.ceiling_dbtp + 0.01, c.name + ": true peak under the ceiling");
    check(crest_loss_db(r.cost) <= tolerances_for(r.target).crest_loss_db + 1e-9, c.name + ": the crest limit holds");
    check(mst::find_step(r.proposal, "mastering") && r.proposal.steps.back().plugin_id == "mastering",
          c.name + ": the console is the last stage");
    check(r.matched_ab_gain_db <= 0.0 &&
              std::fabs(-r.matched_ab_gain_db - std::fabs(r.after.integrated_lufs - r.before.integrated_lufs)) < 1e-9,
          c.name + ": the A/B match is the measured difference");
    std::string text, err;
    MasterReport back;
    check(master_report_to_json(r, text, err) && parse_master_report(text, back, err), c.name + ": JSON round trip: " + err);
    // Every step is a Master step the planner can place; the console's ceiling is the destination's.
    const ProposalStep* con = mst::find_step(r.proposal, "mastering");
    check(con && mst::find_param(*con, "ceiling")->value == r.target.ceiling_dbtp &&
              mst::find_param(*con, "auto_level")->value == 0.0,
          c.name + ": ceiling set, auto-level off");
    for (const auto& x : r.proposal.residuals)
        if (x.verdict != Verdict::Green) check(!x.note.empty(), c.name + ": a non-green measure says why: " + x.value);
}

inline void check_lands(const Case& c) {
    const MasterReport& r = c.report;
    check(std::fabs(r.after.integrated_lufs - r.target.lufs) <= 0.5,
          c.name + ": integrated loudness within 0.5 LU of the target (" + std::to_string(r.after.integrated_lufs) + ")");
    const MasterTolerances tol = tolerances_for(r.target);
    check(worst_core(r.after) <= tol.band_core_db, c.name + ": every 125 Hz-8 kHz band within " + std::to_string(tol.band_core_db) +
                                                         " dB (worst " + std::to_string(worst_core(r.after)) + ")");
    check(row(r, "band_rms")->verdict == Verdict::Green, c.name + ": RMS deviation within 1 dB");
    check(row(r, "band_edge")->verdict == Verdict::Green, c.name + ": outer bands within 3 dB");
    check(row(r, "mono_loss")->verdict == Verdict::Green, c.name + ": mono loss within 3 dB");
}


}  // namespace sonora::analyze::mtest
