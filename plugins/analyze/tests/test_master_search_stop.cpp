// SPDX-License-Identifier: GPL-3.0-or-later
//
// When the Master Assistant's search ends and what it leaves behind
// (ADR-0318, amendment 2026-12-27): it stops when it no longer improves
// instead of spending the budget, a step that does nothing is taken out and one
// that works stays, and the mix's own low end is not cut unless the operator
// asks for the curve. A fake world with a known truth: nothing is rendered.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "master_curve.h"
#include "master_searcher.h"
#include "master_space.h"
#include "master_synth.h"
#include "sonora/analyze/master_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mtest;
namespace mst = sonora::analyze::master;

namespace {

double value(const ChainProposal& c, const char* plugin, const char* id, double fallback) {
    const ProposalStep* s = mst::find_step(c, plugin);
    const ProposalParam* p = s ? mst::find_param(*s, id) : nullptr;
    return p ? p->value : fallback;
}

// The "audio" is the chain's own figures; the measurer reads them back.
class World final : public MasterRenderer, public MasterMeasurer {
public:
    double stuck_db = 0.0;           // a 1 kHz error no parameter can reach
    bool multiband_matters = false;  // band 1's ratio is what brings 2 kHz in
    double low_db = 0.0;             // the mix's 63 Hz against the curve

    bool render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out, double& gr_peak, double& gr_avg,
                std::string&) override {
        out = in;
        out.left[0] = float(value(chain, "mastering", "gain", 0.0) + value(chain, "eq", "output", 0.0));
        out.left[1] = float(value(chain, "multiband", "b1_ratio", 1.0));
        out.left[2] = float(value(chain, "mastering", "low_gain", 0.0));
        gr_peak = gr_avg = 0.0;
        return true;
    }
    bool measure(const StereoBuffer& a, const SpectralTarget&, MasterDiagnosis& d, std::string&) override {
        d = MasterDiagnosis{};
        d.integrated_lufs = -20.0 + a.left[0];
        d.true_peak_dbtp = -10.0;
        d.crest_db = 12.0;
        d.plr_db = 10.0;
        d.band_valid.fill(true);
        d.deviation_db[14] = stuck_db;
        if (multiband_matters) d.deviation_db[17] = std::max(0.0, 4.0 - 4.0 * (a.left[1] - 1.0));
        d.deviation_db[2] = low_db + a.left[2];
        return true;
    }
};

class Count final : public SearchProgress {
public:
    void on_evaluation(int evaluation, int budget, double, const std::vector<FeatureResidual>&) override {
        last_evaluation = evaluation;
        last_budget = budget;
    }
    bool cancelled() const override { return false; }
    int last_evaluation = 0, last_budget = 0;
};

ChainProposal seed(double ratio, double low_gain) {
    ChainProposal c;
    ProposalStep mb, con;
    mb.plugin_id = "multiband";
    mb.params = {{"b1_threshold", -24.0}, {"b1_ratio", ratio}};
    con.plugin_id = "mastering";
    con.params = {{"low_gain", low_gain}, {"gain", 8.0}, {"ceiling", -2.0}};
    c.steps = {mb, con};
    return c;
}

MasterSearchResult run(World& w, const ChainProposal& from, Count& progress, bool keep_low_end = false) {
    MasterSearchRequest r;
    r.excerpt.left.assign(4, 0.0f);
    r.excerpt.right.assign(4, 0.0f);
    r.excerpt.left[1] = 1.0f;  // untreated: no compression
    std::string err;
    w.measure(r.excerpt, mst::sonora_curve(), r.input, err);
    r.curve = mst::sonora_curve();
    r.tolerances = tolerances_for(r.target);
    r.seed = from;
    r.keep_low_end = keep_low_end;
    mst::CmaMasterSearcher s;
    MasterSearchResult out;
    check(s.search(r, w, w, progress, out, err), "the search runs: " + err);
    return out;
}

void a_search_that_stops_improving_ends() {
    World w;
    w.stuck_db = 5.0;
    Count p;
    const MasterSearchResult r = run(w, seed(1.8, 0.0), p);
    check(r.evaluations < kMasterSearchBudget * 2 / 3, "it ends well short of the 300 (" + std::to_string(r.evaluations) + ")");
    check(!r.stopped_at_budget, "and does not claim to have run out of budget");
    check(p.last_evaluation == p.last_budget, "the last progress line says the search is over");
}

void a_step_that_does_nothing_is_taken_out() {
    World w;
    w.stuck_db = 5.0;
    Count p;
    const ChainProposal chain = mst::prune_neutral(run(w, seed(1.8, 0.0), p).proposal);
    check(!mst::find_step(chain, "multiband"), "a multiband that changes no measure is not proposed");
    check(mst::find_step(chain, "mastering") != nullptr, "the console stays");

    World needed;
    needed.multiband_matters = true;
    const ChainProposal kept = mst::prune_neutral(run(needed, seed(1.8, 0.0), p).proposal);
    check(mst::find_step(kept, "multiband") != nullptr, "one that brings a band in stays");
}

void the_low_end_is_kept() {
    World w;
    w.low_db = 3.0;
    Count p;
    check(value(run(w, seed(1.0, -3.0), p, false).proposal, "mastering", "low_gain", 0.0) < 0.0,
          "following the curve, the shelf cuts a bass that is over it");
    check(value(run(w, seed(1.0, -3.0), p, true).proposal, "mastering", "low_gain", 0.0) >= 0.0,
          "keeping the low end, it never does");
}

void the_curve_makes_room_for_the_mix() {
    MasterDiagnosis mix;
    mix.band_valid.fill(true);
    mix.deviation_db[2] = 3.0;    // 63 Hz over the curve
    mix.deviation_db[3] = 9.0;    // 80 Hz far over: a fault
    mix.deviation_db[4] = -2.0;   // 100 Hz under it
    mix.deviation_db[8] = 3.0;    // 250 Hz is not low end
    const SpectralTarget base = mst::sonora_curve();
    SpectralTarget c = base;
    MasterDiagnosis d = mix;
    mst::set_low_end(MasterLowEnd::Curve, c, d);
    check(c.band_db == base.band_db && d.deviation_db == mix.deviation_db, "curve: nothing changes");
    mst::set_low_end(MasterLowEnd::Keep, c, d);
    check(std::fabs(d.deviation_db[2]) < 1e-9 && std::fabs(c.band_db[2] - base.band_db[2] - 3.0) < 1e-9,
          "keep: the mix's bass is the target there");
    check(std::fabs(d.deviation_db[3] - (9.0 - kLowKeepMaxDb)) < 1e-9, "keep: a boom past the limit is still a fault");
    check(d.deviation_db[4] == -2.0 && d.deviation_db[8] == 3.0, "keep: a missing bass and the mids are the curve's");
    c = base;
    d = mix;
    mst::set_low_end(MasterLowEnd::More, c, d);
    check(std::fabs(d.deviation_db[2] + kLowMoreDb) < 1e-9, "more: 63 Hz is now under the target, so it is lifted");
}

void the_report_says_what_was_asked() {
    MasterReport r;
    ProposalStep con;
    con.plugin_id = "mastering";
    r.proposal.steps = {con};
    std::string text, err;
    check(master_report_to_json(r, text, err) && text.find("low_end") == std::string::npos, "curve is not written: " + err);
    r.low_end = MasterLowEnd::More;
    MasterReport back;
    check(master_report_to_json(r, text, err) && parse_master_report(text, back, err) && back.low_end == MasterLowEnd::More,
          "more goes through the parser: " + err);
}

}  // namespace

int main() {
    a_search_that_stops_improving_ends();
    a_step_that_does_nothing_is_taken_out();
    the_low_end_is_kept();
    the_curve_makes_room_for_the_mix();
    the_report_says_what_was_asked();
    if (failures()) return 1;
    std::puts("analyze_master_search_stop: ok");
    return 0;
}
