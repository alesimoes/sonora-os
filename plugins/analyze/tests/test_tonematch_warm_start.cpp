// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real CMA-ES searcher and the warm start (ADR-0310 §2):
// - with `warm_start` unset the search is the one main had before the hook:
//   the evaluation count, the cost and the parameters below were recorded from
//   main's searcher (before this change) on this fixture and are compared
//   here; they are exact to 1e-12 relative, not to the last bit, only because
//   libm's exp/pow may differ in the last digit between systems;
// - a warm start's seed replaces the static seed, so a seed already at the
//   answer converges at the first evaluation;
// - the step scale is the initial sigma: with a negligible one the search
//   cannot leave the seed, with the default it can.
#include <cmath>
#include <cstdio>
#include <string>

#include "predictor_fixture.h"
#include "sonora/analyze/tone_search_fakes.h"
#include "tone_searcher.h"

using namespace sonora::analyze;
using predictor_fixture::check;
using predictor_fixture::failures;

namespace {

constexpr double kTrueDrive = 22.0;

SearchRequest fixture() {
    SearchRequest req;
    req.profile = guitar_profile();
    req.seed.steps.push_back({StepTarget::Track, "", "eq", {}, "", "", {}});
    req.seed.steps.push_back(
        {StepTarget::Track, "", "saturator", {{"drive", 8.0}, {"shape", 0.0}, {"focus", 3000.0}}, "", "", {}});
    req.seed.steps.push_back({StepTarget::Track, "", "amp", {{"head_on", 0.0}}, "", "", {}});
    req.budget = kSearchBudgetQuick;
    for (int i = 0; i < 4800; ++i)
        req.di.samples.push_back(float(0.5 * std::exp(-double(i % 1200) / 150.0) * std::sin(0.05 * i)));
    // The reference goes through a different low-pass than the search's
    // renderer, so no drive matches it exactly: the search has to move
    // along all three axes before it is close enough.
    ChainProposal truth = req.seed;
    truth.steps[1].params[0].value = kTrueDrive;
    FakeChainRenderer other(0.05);
    FakeFeatureExtractor extractor;
    MonoBuffer out;
    std::string error;
    other.render(truth, req.di, out, error);
    extractor.extract(out, req.profile, req.reference, error);
    return req;
}

SearchResult run(const SearchRequest& req) {
    FakeChainRenderer renderer;
    FakeFeatureExtractor extractor;
    tonematch::CmaToneSearcher searcher;
    RecordingProgress progress;
    SearchResult r;
    std::string error;
    check(searcher.search(req, renderer, extractor, progress, r, error), "the search runs: " + error);
    return r;
}

double param(const SearchResult& r, const char* plugin, const char* id) {
    for (const auto& s : r.proposal.steps)
        if (s.plugin_id == plugin)
            for (const auto& p : s.params)
                if (p.id == id) return p.value;
    return std::nan("");
}

bool near(double a, double b) { return std::fabs(a - b) <= 1e-12 * std::fabs(b); }

void test_unset_is_main() {
    const SearchResult r = run(fixture());
    // Recorded from main's searcher (origin/main d353bcba7) on this fixture.
    check(r.evaluations == 18, "the evaluation count is main's: " + std::to_string(r.evaluations));
    check(!r.stopped_at_budget, "it stopped on convergence, as on main");
    check(near(r.cost, 0x1.c6a739d3f4e8p-3), "the cost is main's");
    check(near(param(r, "saturator", "drive"), 0x1.46d0785137dcdp+4), "drive is main's");
    check(param(r, "saturator", "shape") == 0.0, "shape is main's");
    check(near(param(r, "saturator", "focus"), 0x1.fbd6c8722ce94p+11), "focus is main's (a searched axis that moved)");

    SearchRequest again = fixture();
    again.warm_start.reset();
    const SearchResult s = run(again);
    check(s.evaluations == r.evaluations && s.cost == r.cost, "and it is repeatable to the bit");
}

void test_the_seed_is_read() {
    SearchRequest cold = fixture();
    SearchRequest warm = fixture();
    WarmStart w;
    w.seed = cold.seed;
    w.seed.steps[1].params[0].value = kTrueDrive;
    w.model_id = "m/1";
    warm.warm_start = w;
    const SearchResult c = run(cold), h = run(warm);
    check(h.evaluations < c.evaluations, "a seed near the answer needs fewer evaluations");
    check(h.cost <= c.cost, "and ends no worse");
    check(cold.seed.steps[1].params[0].value == 8.0, "the static seed in the request is untouched");

    // A warm seed that differs in shape from the request's seed is the one searched.
    SearchRequest odd = fixture();
    WarmStart v;
    v.seed = odd.seed;
    v.seed.steps[1].params.push_back({"tone", 0.0});
    v.model_id = "m/1";
    odd.warm_start = v;
    const SearchResult o = run(odd);
    check(!std::isnan(param(o, "saturator", "tone")), "the dimensions come from the warm seed");
}

void test_the_step_scale_is_read() {
    const InstrumentProfile profile = guitar_profile();
    SearchRequest narrow = fixture();
    WarmStart w;
    w.seed = narrow.seed;
    w.model_id = "m/1";
    w.step_scale.assign(profile.params.size(), 1e-6);
    narrow.warm_start = w;
    const SearchResult n = run(narrow);
    check(std::fabs(param(n, "saturator", "drive") - 8.0) < 0.01 && std::fabs(param(n, "saturator", "focus") - 3000.0) < 1.0,
          "a negligible step keeps the search at the seed");

    SearchRequest wide = fixture();
    w.step_scale.assign(profile.params.size(), 0.3);
    wide.warm_start = w;
    const SearchResult d = run(wide);
    check(std::fabs(param(d, "saturator", "drive") - 8.0) > 1.0, "a normal step moves it");

    // A scale of the wrong length is ignored (the default sigma), never half used.
    SearchRequest odd = fixture();
    w.step_scale.assign(3, 1e-6);
    odd.warm_start = w;
    const SearchResult o = run(odd);
    check(std::fabs(param(o, "saturator", "drive") - 8.0) > 1.0, "a wrong-length scale falls back to the default sigma");
}

}  // namespace

int main() {
    test_unset_is_main();
    test_the_seed_is_read();
    test_the_step_scale_is_read();
    if (failures()) {
        std::fprintf(stderr, "%d failure(s)\n", failures());
        return 1;
    }
    std::puts("analyze_tonematch_warm_start: ok");
    return 0;
}
