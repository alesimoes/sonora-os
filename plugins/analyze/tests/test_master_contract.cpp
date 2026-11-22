// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant contract (ADR-0318): the destination table and the
// custom bounds; the report round-trips through JSON and the strict parser
// refuses unknown keys, foreign plugins, aux steps and bad band arrays;
// "fix in the mix" fires on the three ADR conditions; the crest limit makes
// the search cost infinite whatever else is green; the fakes run end to
// end; and the planner refuses instead of returning an empty plan.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/master_fakes.h"
#include "sonora/analyze/master_planner.h"
#include "sonora/analyze/master_report.h"
#include "sonora/analyze/master_search.h"
#include "sonora/analyze/master_target.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

std::string replace(std::string text, const std::string& from, const std::string& to) {
    const std::size_t at = text.find(from);
    // A missing needle would make a refusal test pass for the wrong reason.
    if (at == std::string::npos) {
        check(false, ("needle present in the report: " + from).c_str());
        return text;
    }
    text.replace(at, from.size(), to);
    return text;
}

void test_destinations() {
    struct Row {
        MasterDestination d;
        double lufs, ceiling;
    };
    const Row rows[] = {{MasterDestination::Sonora, -12, -2},
                        {MasterDestination::Streaming, -14, -1},
                        {MasterDestination::Album, -16, -1},
                        {MasterDestination::Broadcast, -23, -1}};
    std::string error;
    for (const Row& r : rows) {
        const LoudnessTarget t = destination_target(r.d);
        check(t.lufs == r.lufs && t.ceiling_dbtp == r.ceiling, "destination preset figures");
        check(loudness_target_valid(t, error), "a preset is valid");
        LoudnessTarget moved = t;
        moved.lufs += 1.0;
        check(!loudness_target_valid(moved, error), "a preset with other figures is refused");
    }
    LoudnessTarget defaults;
    check(defaults.lufs == -12.0 && defaults.ceiling_dbtp == -2.0, "default target is the bounce default");
    check(loudness_target_valid({MasterDestination::Custom, -30.0, -0.1}, error), "custom at its bounds");
    check(!loudness_target_valid({MasterDestination::Custom, -5.0, -1.0}, error), "custom louder than -6 refused");
    check(!loudness_target_valid({MasterDestination::Custom, -14.0, 0.0}, error), "custom ceiling above -0.1 refused");
    check(!loudness_target_valid({MasterDestination::Custom, NAN, -1.0}, error), "non-finite target refused");
    check(tolerances_for(destination_target(MasterDestination::Sonora)).crest_loss_db == 6.0, "crest 6 dB at -12");
    check(tolerances_for(destination_target(MasterDestination::Streaming)).crest_loss_db == 4.0, "crest 4 dB at -14");
    check(turn_down_at(-12.0, -14.0) == 2.0 && turn_down_at(-16.0, -14.0) == 0.0, "turn-down at destination");
}

MasterDiagnosis sample_diagnosis(double offset) {
    MasterDiagnosis d;
    d.integrated_lufs = -18.0 + offset;
    d.max_short_term_lufs = -15.0 + offset;
    d.loudness_range_lu = 6.5;
    d.true_peak_dbtp = -3.0;
    d.crest_db = 14.0;
    d.plr_db = 15.0;
    d.correlation = 0.5;
    d.low_side_db = -20.0;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        d.band_valid[i] = i < kThirdOctaveBands - 1;  // the top band absent, as at a low rate
        d.band_db[i] = -30.0 + 0.25 * i;
        d.deviation_db[i] = 0.25 * (i % 5) - 0.5;
        d.mono_loss_db[i] = 0.5;
    }
    return d;
}

ChainProposal sample_chain() {
    ChainProposal p;
    ProposalStep eq;
    eq.plugin_id = "eq";
    eq.params = {{"band1_freq", 250.0}, {"band1_gain", -2.5}};
    ProposalStep console;
    console.plugin_id = "mastering";
    console.params = {{"gain", 6.0}, {"ceiling", -2.0}, {"auto_level", 0.0}};
    p.steps = {eq, console};
    return p;
}

MasterReport sample_report() {
    MasterReport r;
    r.before = sample_diagnosis(0.0);
    r.after = sample_diagnosis(6.0);
    r.proposal = sample_chain();
    r.cost = {2.5, 0.75, 14.0, 11.0, 6.5, 5.0, -14.0, 2.0};
    r.matched_ab_gain_db = -6.0;
    r.evaluations = 40;
    r.stopped_at_budget = true;
    r.proposal.residuals = master_residuals(r.target, tolerances_for(r.target), r.before, r.after, r.cost);
    return r;
}

void test_report_round_trip() {
    const MasterReport r = sample_report();
    std::string text, error;
    check(master_report_to_json(r, text, error), "report is written");
    MasterReport back;
    check(parse_master_report(text, back, error), "report parses back");
    std::string again;
    check(master_report_to_json(back, again, error) && again == text, "round trip is exact");
    check(back.after.band_valid == r.after.band_valid, "invalid bands stay invalid (null)");
    check(back.proposal.steps.size() == 2 && back.proposal.steps[1].plugin_id == "mastering", "chain kept in order");

    check(!parse_master_report(replace(text, "\"schema\": 1", "\"schema\": 2"), back, error), "schema 2 refused");
    check(!parse_master_report(replace(text, "\"evaluations\"", "\"surprise\": 1, \"evaluations\""), back, error),
          "unknown key refused");
    check(!parse_master_report(replace(text, "\"plugin_id\": \"eq\"", "\"plugin_id\": \"amp\""), back, error),
          "plugin outside eq|multiband|imager|mastering refused");
    check(!parse_master_report(replace(text, "\"destination\": \"sonora\"", "\"destination\": \"loud\""), back, error),
          "unknown destination refused");
    check(!parse_master_report(replace(text, "\"band_db\": [", "\"band_db\": [1, "), back, error),
          "a band array of the wrong length refused");
    check(!parse_master_report(replace(text, "\"curve\": \"sonora\"", "\"curve\": \"magic\""), back, error),
          "unknown curve refused");

    MasterReport aux = r;
    aux.proposal.steps[0].target = StepTarget::NewAux;
    check(!master_report_to_json(aux, text, error), "a step off the Master strip is refused");
    MasterReport fix = r;
    fix.fix_in_mix = true;
    check(!master_report_to_json(fix, text, error), "fix in the mix without a reason is refused");
}

// PR-D: which first guess won and whether density alone is the problem are
// optional keys: a report written without them (every earlier one) still
// reads, and with them the round trip is exact.
void test_optional_keys() {
    MasterReport r = sample_report();
    std::string plain, error;
    check(master_report_to_json(r, plain, error), "plain report written");
    check(plain.find("\"dense_mix\"") == std::string::npos && plain.find("\"seed\"") == std::string::npos,
          "the optional keys are absent when unset");
    MasterReport back;
    check(parse_master_report(plain, back, error) && !back.dense_mix && back.seed_used.empty(), "and read as unset");
    r.dense_mix = true;
    r.seed_used = "rules";
    std::string text;
    check(master_report_to_json(r, text, error), "report with the optional keys written");
    check(parse_master_report(text, back, error) && back.dense_mix && back.seed_used == "rules", "they read back");
    std::string again;
    check(master_report_to_json(back, again, error) && again == text, "round trip with them is exact");
    check(!parse_master_report(replace(text, "\"seed\": \"rules\"", "\"seed\": 3"), back, error), "a seed that is not a string is refused");
}

void test_fix_in_mix() {
    std::string reason;
    MasterDiagnosis d = sample_diagnosis(0.0);
    check(!needs_fix_in_mix(d, reason), "a balanced mix is the master's job");
    d.deviation_db[8] = 6.5;  // 250 Hz
    check(needs_fix_in_mix(d, reason) && reason.find("250 Hz") != std::string::npos, "a band >6 dB off");
    d = sample_diagnosis(0.0);
    d.deviation_db[kThirdOctaveBands - 1] = 9.0;  // invalid band: cannot be judged
    check(!needs_fix_in_mix(d, reason), "an invalid band is not judged");
    d = sample_diagnosis(0.0);
    d.low_side_db = 0.5;
    check(needs_fix_in_mix(d, reason), "low-end side louder than mid");
    d = sample_diagnosis(0.0);
    d.correlation = -0.1;
    check(needs_fix_in_mix(d, reason), "negative correlation");
}

void test_crest_is_hard() {
    const LoudnessTarget t;
    const MasterTolerances tol = tolerances_for(t);
    MasterDiagnosis after = sample_diagnosis(0.0);
    after.integrated_lufs = t.lufs;
    MasterCost cost;
    cost.crest_before_db = 14.0;
    cost.crest_after_db = 14.0 - tol.crest_loss_db;
    const auto at_limit = master_residuals(t, tol, after, after, cost);
    check(std::isfinite(master_search_cost(at_limit, tol, cost)), "crest loss at the limit is allowed");
    cost.crest_after_db -= 0.01;
    const auto past = master_residuals(t, tol, after, after, cost);
    check(std::isinf(master_search_cost(past, tol, cost)), "crest loss past the limit costs infinity");
    after.true_peak_dbtp = t.ceiling_dbtp + 0.1;
    bool tp_red = false;
    for (const auto& r : master_residuals(t, tol, after, after, cost))
        if (r.value == "true_peak") tp_red = r.verdict == Verdict::Red;
    check(tp_red, "true peak over the ceiling is red");
}

class Progress final : public SearchProgress {
public:
    void on_evaluation(int, int, double, const std::vector<FeatureResidual>&) override { ++calls; }
    bool cancelled() const override { return cancel; }
    int calls = 0;
    bool cancel = false;
};

void test_fakes() {
    MasterSearchRequest req;
    req.tolerances = tolerances_for(req.target);
    req.excerpt.left.assign(4800, 0.0f);
    req.excerpt.right.assign(4800, 0.0f);
    for (std::size_t i = 0; i < req.excerpt.left.size(); ++i) {
        const float x = static_cast<float>(0.1 * std::sin(0.05 * double(i)));
        req.excerpt.left[i] = x;
        req.excerpt.right[i] = 0.9f * x;
    }
    req.seed = sample_chain();
    // +20 dB lifts the 0.1 peak to 1.0, past the -2 dB ceiling, so the clip engages.
    req.seed.steps[1].params[0].value = 20.0;
    FakeMasterRenderer renderer;
    FakeMasterMeasurer measurer;
    std::string error;
    check(measurer.measure(req.excerpt, req.curve, req.input, error), "fake measurer runs");
    FakeMasterSearcher searcher;
    Progress progress;
    MasterSearchResult res;
    check(searcher.search(req, renderer, measurer, progress, res, error), "fake search runs");
    check(renderer.renders == 1 && progress.calls == 1 && res.evaluations == 1, "one evaluation reported");
    check(res.after.true_peak_dbtp <= -2.0 + 1e-6, "fake chain holds the ceiling");
    check(res.cost.gr_peak_db > 0.0, "fake chain reports gain reduction");
    std::string why;
    check(proposal_valid(res.proposal, master_plugins(), why), "fake proposal is a valid master chain");
    progress.cancel = true;
    MasterSearchResult cancelled;
    check(searcher.search(req, renderer, measurer, progress, cancelled, error) && cancelled.cancelled,
          "cancel is honoured");
}

// The real planner (PR-B) is tested on a History in test_master_plan.cpp; the
// contract keeps this: a snapshot with no session is a refusal, never an
// empty plan that would look like "nothing to do".
void test_planner_refuses_no_session() {
    MasterAssistantPlanner planner(sample_report());
    sonora::model::Snapshot at;
    sonora::model::Plan plan;
    std::string error;
    check(!planner.propose(at, plan, error) && error.find("empty") != std::string::npos,
          "planner refuses a snapshot with no session");
}

}  // namespace

int main() {
    test_destinations();
    test_report_round_trip();
    test_optional_keys();
    test_fix_in_mix();
    test_crest_is_hard();
    test_fakes();
    test_planner_refuses_no_session();
    if (g_failures) return 1;
    std::puts("analyze_master_contract: ok");
    return 0;
}
