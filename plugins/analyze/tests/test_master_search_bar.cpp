// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan bar PR-B left open (planning/plans/ai.master.md, ADR-0318 §8):
//  space        multiband and imager enter the search with real freedom
//  rules_seed   ADR-0046's table is a seed, mapped by parameter id
//  fake_*       which seed the search starts from (a fake world with a known
//               optimum: no processor is rendered)
//  wide         a mix whose mids and highs are too wide is narrowed there
//               (the +-15 % width is searched), correlation back to green
//  work         what a run renders is counted, not timed: renders and audio
//               seconds, against the budget (no wall clock in a ctest)
//  dense_apply  a crushed mix is a red verdict AND its level-only chain applies
//  long4        NOT a ctest entry: the full 300-render budget on 4-minute mixes,
//               with the wall time, the CPU time and the work, for the PR
#include <atomic>
#include <ctime>
#include <set>

#include "master_cases.h"
#include "master_rules_seed.h"
#include "sonora/analyze/master_planner.h"
#include "sonora/model/history.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/plan.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mtest;

namespace {

const ProposalParam* param(const ChainProposal& c, const char* plugin, const char* id) {
    const ProposalStep* s = mst::find_step(c, plugin);
    return s ? mst::find_param(*s, id) : nullptr;
}

// ---- space -----------------------------------------------------------------

void test_space() {
    mst::SeedInputs in;
    in.before.integrated_lufs = -18.0;
    in.before.plr_db = 12.0;
    for (int i = 0; i < kThirdOctaveBands; ++i) in.before.band_valid[i] = true;  // on the curve: nothing to cut
    const ChainProposal seed = mst::build_seed(in);
    check(mst::prune_neutral(seed).steps.size() == 1, "a mix on the curve seeds nothing but the console");

    const std::vector<mst::MasterDim> dims = mst::master_dims(seed);
    std::set<std::string> ids;
    for (const mst::MasterDim& d : dims) ids.insert(seed.steps[d.step].plugin_id + "." + seed.steps[d.step].params[d.param].id);
    for (int k = 1; k <= 3; ++k)
        for (const char* what : {"threshold", "ratio", "attack", "release"})
            check(ids.count("multiband.b" + std::to_string(k) + "_" + what) == 1,
                  std::string("the multiband's band ") + std::to_string(k) + " " + what + " is searched although the seed is neutral");
    for (const char* id : {"width_low", "low_xover", "high_xover", "width_mid", "width_high"})
        check(ids.count(std::string("imager.") + id) == 1, std::string("the imager's ") + id + " is searched although the seed is neutral");

    // The bounds are the plan's: mid and high width within +-15 %, a ratio up to 3:1.
    std::vector<double> lo(dims.size(), 0.0), hi(dims.size(), 1.0);
    const ChainProposal at_lo = mst::decode_point(dims, seed, lo), at_hi = mst::decode_point(dims, seed, hi);
    check(param(at_lo, "imager", "width_mid")->value == 85.0 && param(at_hi, "imager", "width_mid")->value == 115.0 &&
              param(at_lo, "imager", "width_high")->value == 85.0 && param(at_hi, "imager", "width_high")->value == 115.0,
          "mid and high width reach 85 % and 115 %, no further");
    check(param(at_lo, "multiband", "b2_ratio")->value == 1.0 && param(at_hi, "multiband", "b2_ratio")->value == 3.0,
          "the multiband ratio spans 1:1 to 3:1");
    check(param(at_lo, "imager", "width_low")->value == 0.0, "the low width reaches mono");

    // A candidate the search makes of them is a real chain, and a neutral one is still pruned.
    std::vector<double> mid(dims.size(), 0.5);
    const ChainProposal moved = mst::prune_neutral(mst::decode_point(dims, seed, mid));
    check(mst::find_step(moved, "multiband") && mst::find_step(moved, "imager"), "a moved multiband and imager stay in the chain");
    check(mst::prune_neutral(mst::decode_point(dims, seed, std::vector<double>(dims.size(), 0.0))).steps.size() <= 3,
          "and nothing is added to the chain that does not move");
}

// ---- rules seed ------------------------------------------------------------

void test_rules_seed() {
    const MasteringRules& rules = rule_table();
    // The mapping is by id: a suggestion whose value n is n + 0.25 puts each into the console parameter of that id.
    MasteringSuggestion s;
    const sonora::native::Descriptor& d = sonora::native::mastering_descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i) s.values.push_back(float(i) + 0.25f);
    ChainProposal analytic;
    analytic.steps.push_back({});
    analytic.steps[0].plugin_id = "eq";
    analytic.steps[0].params = {{"output", 2.0}, {"bell1_on", 1.0}, {"bell1_gain", -4.0}};
    analytic.steps.push_back({});
    analytic.steps[1].plugin_id = "multiband";
    analytic.steps[1].params = {{"b1_ratio", 1.8}, {"b1_threshold", -24.0}};
    analytic.steps.push_back({});
    analytic.steps[2].plugin_id = "imager";
    analytic.steps[2].params = {{"width_low", 20.0}, {"width_mid", 100.0}};
    analytic.steps.push_back({});
    analytic.steps[3].plugin_id = "mastering";
    analytic.steps[3].params = {{"high_gain", 0.0}, {"comp_ratio", 2.0}, {"gain", 7.0}, {"ceiling", -2.0}, {"auto_level", 0.0}};
    const ChainProposal alt = mst::rules_seed_from(s, analytic);
    std::uint32_t high = 0, ratio = 0;
    for (std::uint32_t i = 0; i < d.param_count; ++i) {
        if (std::string(d.params[i].id) == "high_gain") high = i;
        if (std::string(d.params[i].id) == "comp_ratio") ratio = i;
    }
    check(param(alt, "mastering", "high_gain")->value == double(high) + 0.25, "high_gain comes from the table's value by id");
    check(param(alt, "mastering", "comp_ratio")->value == double(ratio) + 0.25, "so does the ratio");
    check(param(alt, "mastering", "gain")->value == 7.0 && param(alt, "mastering", "ceiling")->value == -2.0 &&
              param(alt, "mastering", "auto_level")->value == 0.0,
          "the level move, the ceiling and auto-level are the analytic seed's");
    check(mst::find_step(alt, "eq")->params.size() == 1 && param(alt, "eq", "output")->value == 2.0,
          "the eq keeps its output and no cut: the table has none");
    check(param(alt, "multiband", "b1_ratio")->value == 1.0 && param(alt, "imager", "width_low")->value == 100.0,
          "multiband and imager start neutral");
    check(mst::prune_neutral(alt).steps.size() == 2, "a neutral start prunes to the eq output and the console");

    // On real mixes with a known truth (ADR-0046): a dull top is lifted, a dense mix is not compressed,
    // a dynamic one is glued.
    auto seed_of = [&](const MixSpec& spec, ChainProposal& analytic_out) {
        const StereoBuffer song = make_mix(spec);
        mst::MasterAnalyser a;
        MasterDiagnosis before;
        mst::ExtraMeasures extras;
        std::string err;
        check(a.measure(song, mst::sonora_curve(), before, err) && mst::measure_extras(song, extras, err), "measured: " + err);
        analytic_out = mst::build_seed({before, extras, LoudnessTarget{}});
        ChainProposal out;
        check(mst::build_rules_seed(song, rules, analytic_out, LoudnessTarget{}, out, err), "the rule seed builds: " + err);
        return out;
    };
    MixSpec dull;
    dull.shelf_db = -5.0;
    dull.lufs = -20.0;
    dull.seed = 12;
    ChainProposal a1;
    const ChainProposal r1 = seed_of(dull, a1);
    check(param(r1, "mastering", "high_gain")->value >= 0.5, "a mix 5 dB down above 6 kHz gets a high shelf lift from the table");
    check(param(r1, "mastering", "gain")->value == param(a1, "mastering", "gain")->value, "at the analytic seed's level");
    MixSpec dense;
    dense.crush = 4.0;
    dense.punch = 0.1;
    dense.lufs = -9.0;
    dense.seed = 14;
    ChainProposal a2;
    check(param(seed_of(dense, a2), "mastering", "comp_ratio")->value == 1.0, "a dense mix keeps the compressor at 1:1");
    MixSpec dynamic;
    dynamic.lufs = -26.0;
    dynamic.punch = 0.9;
    dynamic.decay_s = 0.04;
    dynamic.seed = 17;
    ChainProposal a3;
    check(param(seed_of(dynamic, a3), "mastering", "comp_ratio")->value >= 1.5, "a dynamic mix gets glue compression");
}

// ---- fake world ------------------------------------------------------------
// The signal carries two numbers instead of audio: the console's high_gain and
// the level move. The measure reads them back. The truth is high_gain = 3 dB:
// the 1 kHz band is (3 - high_gain) dB off the curve, everything else is perfect.

class WorldRenderer final : public MasterRenderer {
public:
    bool render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out, double& gr_peak, double& gr_avg,
                std::string&) override {
        out = in;
        const ProposalParam* h = param(chain, "mastering", "high_gain");
        const ProposalParam* g = param(chain, "mastering", "gain");
        const ProposalParam* o = param(chain, "eq", "output");
        out.left[0] = float(h ? h->value : 0.0);
        out.left[1] = float((g ? g->value : 0.0) + (o ? o->value : 0.0));
        gr_peak = gr_avg = 0.0;
        return true;
    }
};

class WorldMeasurer final : public MasterMeasurer {
public:
    bool measure(const StereoBuffer& a, const SpectralTarget&, MasterDiagnosis& d, std::string&) override {
        d = MasterDiagnosis{};
        d.integrated_lufs = -20.0 + a.left[1];
        d.true_peak_dbtp = -10.0;
        d.crest_db = 12.0;
        d.plr_db = 10.0;
        d.band_valid.fill(true);
        d.deviation_db[14] = 3.0 - a.left[0];
        return true;
    }
};

ChainProposal world_seed(double high_gain) {
    ChainProposal c;
    ProposalStep con;
    con.plugin_id = "mastering";
    con.params = {{"high_gain", high_gain}, {"gain", 0.0}, {"ceiling", -2.0}, {"auto_level", 0.0}};
    c.steps.push_back(con);
    return c;
}

MasterSearchRequest world_request(double analytic_high, double rules_high, int budget) {
    WorldMeasurer m;
    MasterSearchRequest r;
    r.excerpt.left.assign(4, 0.0f);
    r.excerpt.right.assign(4, 0.0f);
    std::string err;
    m.measure(r.excerpt, mst::sonora_curve(), r.input, err);
    r.curve = mst::sonora_curve();
    r.tolerances = tolerances_for(r.target);
    r.seed = world_seed(analytic_high);
    if (rules_high > -100.0) r.alt_seed = world_seed(rules_high);
    r.budget = budget;
    return r;
}

MasterSearchResult world_run(const MasterSearchRequest& req) {
    WorldRenderer r;
    WorldMeasurer m;
    Silent p;
    mst::CmaMasterSearcher s;
    MasterSearchResult out;
    std::string err;
    check(s.search(req, r, m, p, out, err), "the fake-world search runs: " + err);
    return out;
}

// A one-line account of the no-table world run at `budget`, for a failure message.
std::string world_note(int budget) {
    const MasterSearchResult r = world_run(world_request(0.0, -1000.0, budget));
    return "high_gain " + std::to_string(param(r.proposal, "mastering", "high_gain")->value) + ", " +
           std::to_string(r.evaluations) + " evals, cost " + std::to_string(r.search_cost);
}

void test_fake_seed_choice() {
    // The rule table's guess is the truth: it costs least, it is the one searched, and nothing is left to do.
    MasterSearchResult a = world_run(world_request(0.0, 3.0, 100));
    check(a.seed_used == "rules", "the table's seed is the one the chain grew from when it costs less");
    check(std::fabs(param(a.proposal, "mastering", "high_gain")->value - 3.0) < 1e-9 && !a.stopped_at_budget,
          "and it is kept as it is: already on the target");
    // The analytic guess is the truth: the table's seed is not even needed.
    MasterSearchResult b = world_run(world_request(3.0, 0.0, 100));
    check(b.seed_used == "analytic", "the analytic seed wins when it costs less");
    // No table: the analytic seed, and the search still finds the optimum.
    MasterSearchResult c = world_run(world_request(0.0, -1000.0, 100));
    check(c.seed_used == "analytic" && std::fabs(param(c.proposal, "mastering", "high_gain")->value - 3.0) <= 0.75,
          "without a table the analytic seed is searched to the optimum (seed " + c.seed_used + ", high_gain " +
              std::to_string(param(c.proposal, "mastering", "high_gain")->value) + ", " + std::to_string(c.evaluations) +
              " evals, cost " + std::to_string(c.search_cost) + ", gain " +
              std::to_string(param(c.proposal, "mastering", "gain")->value) + "; with 300: " + world_note(300) + ")");
}

void test_fake_race() {
    // The two guesses are equally far (-3 dB and +3 dB): the calibrated seeds tie, so with budget to spare both are
    // searched for two generations and the one that does better continues. Either way the optimum is found.
    MasterSearchResult r = world_run(world_request(0.0, 6.0, 300));
    check(!r.stopped_at_budget && std::fabs(param(r.proposal, "mastering", "high_gain")->value - 3.0) <= 0.75,
          "a race between equally far seeds still reaches the optimum");
    check(r.seed_used == "analytic" || r.seed_used == "rules", "and names the seed it grew from");
    MasterSearchResult again = world_run(world_request(0.0, 6.0, 300));
    check(again.evaluations == r.evaluations && again.seed_used == r.seed_used && again.search_cost == r.search_cost,
          "the race is deterministic");
}

// ---- wide mids -------------------------------------------------------------

void test_wide_mids() {
    MixSpec m;
    m.side = 0.9;  // side almost as strong as mid in every band: correlation about 0.1, under the 0.2 floor
    m.lufs = -18.0;
    m.seed = 18;
    m.seconds = 6.0;  // shorter than the default 10 s: the case ran 49 s; the budget the run uses is unchanged
    Case c = run_case("8 wide mids and highs", m, LoudnessTarget{}, 4.0, 2.0);
    print(c);
    common_checks(c);
    const MasterReport& r = c.report;
    check(r.before.correlation < 0.2, "8: the mix starts under the correlation floor (" + std::to_string(r.before.correlation) + ")");
    // ADR-0318 section 9: the imager is searched, its mid and high stay inside 85..115 %, and a step that ends neutral
    // is pruned. It does not narrow on its own (the owner decided so: the correlation floor is met by the console
    // width here, and nothing in the objective rewards moving the imager).
    const ProposalStep* im = mst::find_step(r.proposal, "imager");
    if (im) {
        const double mid = mst::find_param(*im, "width_mid")->value;
        const double high = mst::find_param(*im, "width_high")->value;
        check(mid >= 85.0 && mid <= 115.0 && high >= 85.0 && high <= 115.0,
              "8: the imager's mid and high stay inside 85..115 % (mid " + std::to_string(mid) + ", high " + std::to_string(high) + ")");
    }
    check(!im || mst::prune_neutral(r.proposal).steps.size() == r.proposal.steps.size(), "8: the chain carries no neutral imager step");
    check(r.after.correlation > r.before.correlation + 0.05, "8: the correlation improves (" + std::to_string(r.after.correlation) + ")");
    check(row(r, "correlation")->verdict == Verdict::Green, "8: the correlation row is green");
    check(r.seed_used == "analytic" || r.seed_used == "rules", "8: the report names the seed");
}

// ---- work ------------------------------------------------------------------

struct Work {
    std::atomic<long> renders{0};
    std::atomic<long> samples{0};
};

class CountingRenderer final : public MasterRenderer {
public:
    explicit CountingRenderer(Work& w) : work_(w) {}
    bool render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out, double& gr_peak, double& gr_avg,
                std::string& error) override {
        ++work_.renders;
        work_.samples += long(in.left.size());
        return inner_.render(chain, in, out, gr_peak, gr_avg, error);
    }

private:
    Work& work_;
    mst::NativeMasterRenderer inner_;
};

struct Counted {
    MasterReport report;
    Work work;
    double wall_s = 0.0, cpu_s = 0.0;
    double song_s = 0.0, excerpt_s = 0.0;
};

void run_counted(const MixSpec& spec, LoudnessTarget target, int budget, double loud_s, double quiet_s, Counted& out) {
    const StereoBuffer song = make_mix(spec);
    mst::MasterRunOptions o;
    o.target = target;
    o.curve = mst::sonora_curve();
    o.rules = &rule_table();
    o.budget = budget;
    o.loud_excerpt_s = loud_s;
    o.quiet_excerpt_s = quiet_s;
    CountingRenderer renderer(out.work);
    mst::MasterAnalyser measurer;
    mst::CmaMasterSearcher searcher([&out] { return std::unique_ptr<MasterRenderer>(new CountingRenderer(out.work)); },
                                    [] { return std::unique_ptr<MasterMeasurer>(new mst::MasterAnalyser()); }, g_workers);
    Silent progress;
    bool cancelled = false;
    std::string err;
    const std::clock_t c0 = std::clock();
    const auto t0 = std::chrono::steady_clock::now();
    check(mst::run_master(song, o, renderer, measurer, searcher, progress, out.report, cancelled, err) && !cancelled,
          "the counted run succeeds: " + err);
    out.wall_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    out.cpu_s = double(std::clock() - c0) / CLOCKS_PER_SEC;
    out.song_s = double(song.left.size()) / song.sample_rate;
    mst::Excerpt ex;
    if (mst::pick_excerpt(song, loud_s, quiet_s, ex, err))
        out.excerpt_s = double(ex.loud.left.size() + ex.quiet.left.size()) / song.sample_rate;
}

// What a search may render: the budget in excerpts (loud and quiet), plus the whole-song verification
// (one render, at most kCrestBackoffSteps re-renders and one loudness fix, each with the quiet excerpt).
double work_ceiling_s(const Counted& c, int budget, double quiet_s) {
    return double(budget) * c.excerpt_s + double(mst::kCrestBackoffSteps + 2) * (c.song_s + quiet_s);
}

void print_work(const char* name, const Counted& c, int budget) {
    const double rendered_s = double(c.work.samples.load()) / kRate;
    std::printf("work %-26s evals %3d/%3d  renders %4ld  audio rendered %7.0f s (%.1f per evaluation, excerpt %.0f s)  wall %6.1f s  cpu %6.1f s  "
                "cpu per audio second %.3f  seed %s\n",
                name, c.report.evaluations, budget, c.work.renders.load(), rendered_s,
                c.report.evaluations ? rendered_s / c.report.evaluations : 0.0, c.excerpt_s, c.wall_s, c.cpu_s,
                rendered_s > 0 ? c.cpu_s / rendered_s : 0.0, c.report.seed_used.c_str());
}

void test_work() {
    MixSpec m;
    m.seconds = 24.0;
    m.quiet_intro_s = 10.0;
    m.quiet_db = -18.0;
    m.bump_db = 4.0;
    m.lufs = -19.0;
    m.seed = 15;
    const int budget = quick() ? kMasterSearchBudgetQuick : 120;
    Counted c;
    run_counted(m, LoudnessTarget{}, budget, 10.0, 5.0, c);
    print_work("24 s, 10+5 s excerpts", c, budget);
    check(c.report.evaluations <= budget, "the search never evaluates more than its budget");
    check(c.work.renders.load() > c.report.evaluations, "every evaluation renders (the loud excerpt and the quiet one)");
    check(double(c.work.samples.load()) / kRate <= work_ceiling_s(c, budget, 5.0),
          "the audio rendered is within the budget in excerpts plus the whole-song verification");
    check(c.report.seed_used == "analytic" || c.report.seed_used == "rules", "the seed is named");
}

// ---- a crushed mix ---------------------------------------------------------

void test_dense_apply() {
    MixSpec m;
    m.crush = 4.0;
    m.punch = 0.1;
    m.lufs = -9.0;
    m.seed = 14;
    Case c = run_case("4 crushed -9LUFS (dense)", m, LoudnessTarget{});
    print(c);
    common_checks(c);
    const MasterReport& r = c.report;
    check(r.fix_in_mix && r.dense_mix, "4: fix in the mix, for density alone");
    const FeatureResidual* mix_crest = row(r, "crest_mix");
    check(mix_crest && mix_crest->verdict == Verdict::Red && mix_crest->note.find("crushed") != std::string::npos,
          "4: the crest of the mix itself is a RED verdict in the report, with its note");
    check(row(r, "crest_loss")->verdict == Verdict::Green, "4: the chain costs no crest, and the row that says so stays green");

    // Level only: the planner applies it, says so, and undo gives the Master back.
    using namespace sonora::model;
    SessionSettings settings;
    settings.name = "dense";
    History h{new_session(settings)};
    const Snapshot before = h.current();
    MasterAssistantPlanner planner(r);
    Plan plan;
    std::string err;
    check(planner.propose(h.current(), plan, err), "4: a dense mix whose chain only turns the level down is applied: " + err);
    bool noted = false;
    for (const auto& n : plan.notes) noted = noted || n.subject == "Dense mix";
    check(noted, "4: the plan says the mix is dense and what the chain does");
    PlanReceipt receipt;
    check(accept_plan(h, plan, Selection::all(plan), receipt, err), "4: accepted: " + err);
    check(undo_plan(h, receipt, err) && *h.current().edit == *before.edit, "4: one undo gives the Master back");

    // The same mix with a chain that does limit is refused: that is the part that is not safe.
    MasterReport limiting = r;
    limiting.cost.gr_peak_db = 3.0;
    check(!MasterAssistantPlanner(limiting).propose(h.current(), plan, err) && err.find("gain reduction") != std::string::npos,
          "4: a dense mix whose chain would limit is still refused, with the reason");
}

// ---- the full budget on 4-minute mixes (not a ctest entry) ------------------

void test_long4() {
    struct Spec {
        const char* name;
        MixSpec mix;
        LoudnessTarget target;
    };
    Spec specs[3];
    specs[0].name = "4 min +4dB@250, -18";
    specs[0].mix.bump_db = 4.0;
    specs[0].mix.lufs = -18.0;
    specs[0].mix.quiet_intro_s = 20.0;
    specs[0].mix.quiet_db = -16.0;
    specs[0].mix.seed = 51;
    specs[1].name = "4 min dynamic, -26 to -12";
    specs[1].mix.lufs = -26.0;
    specs[1].mix.punch = 0.9;
    specs[1].mix.decay_s = 0.04;
    specs[1].mix.seed = 52;
    specs[2].name = "4 min wide mids, -20";
    specs[2].mix.side = 0.9;
    specs[2].mix.shelf_db = -4.0;
    specs[2].mix.lufs = -20.0;
    specs[2].mix.seed = 53;
    for (Spec& s : specs) {
        s.mix.seconds = 240.0;
        Counted c;
        run_counted(s.mix, s.target, kMasterSearchBudget, mst::kLoudExcerptS, mst::kQuietExcerptS, c);
        print_work(s.name, c, kMasterSearchBudget);
        const MasterReport& r = c.report;
        std::printf("    LUFS %.1f -> %.1f (target %.0f)  TP %.2f  crest %.1f -> %.1f  GR %.1f/%.1f  corr %.2f -> %.2f  %s%s\n",
                    r.before.integrated_lufs, r.after.integrated_lufs, r.target.lufs, r.after.true_peak_dbtp, r.cost.crest_before_db,
                    r.cost.crest_after_db, r.cost.gr_peak_db, r.cost.gr_average_db, r.before.correlation, r.after.correlation,
                    r.stopped_at_budget ? "budget" : "converged", r.fix_in_mix ? "  fix-in-mix" : "");
        for (const auto& x : r.proposal.residuals)
            if (x.verdict != Verdict::Green) std::printf("    %-14s %s  %.2f of %.2f  %s\n", x.value.c_str(), verdict_name(x.verdict), x.distance, x.tolerance, x.note.c_str());
        common_checks(Case{s.name, StereoBuffer{}, mst::MasterRunOptions{}, r, true, c.wall_s});
        check(c.report.evaluations <= kMasterSearchBudget, "long: within the budget");
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const std::string which = argc > 1 ? argv[1] : "all";
    struct Entry {
        const char* name;
        void (*fn)();
    };
    const Entry entries[] = {{"space", test_space},       {"rules_seed", test_rules_seed},    {"fake_seed", test_fake_seed_choice},
                             {"fake_race", test_fake_race}, {"wide", test_wide_mids},         {"work", test_work},
                             {"dense_apply", test_dense_apply}, {"long4", test_long4}};
    bool ran = false;
    for (const Entry& e : entries)
        if ((which == "all" && std::string(e.name) != "long4") || which == e.name) {
            e.fn();
            ran = true;
        }
    if (!ran) {
        std::fprintf(stderr, "unknown case '%s'\n", which.c_str());
        return 2;
    }
    if (failures()) return 1;
    std::printf("analyze_master_search_bar %s: ok\n", which.c_str());
    return 0;
}
