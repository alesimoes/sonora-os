// SPDX-License-Identifier: GPL-3.0-or-later
//
// The predictor warm-start contract (ADR-0310): heads by profile; off, no
// predictor, a failing or an inconsistent prediction all fall back to the
// plain search with a reason, and the result is bit-identical to a request
// that never had the field; a good prediction reaches the same verdict in
// fewer evaluations against the fakes' known answer; the shared feature
// vector and parameter scale behave as schema.md says.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "sonora/analyze/param_predictor.h"
#include "sonora/analyze/param_predictor_fakes.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

constexpr double kTrueDrive = 22.0;

// The reference is the fake chain at a known drive, measured by the fake
// extractor: the search has an exact answer to find.
SearchRequest known_answer_request() {
    SearchRequest req;
    req.profile = guitar_profile();
    req.seed = saturator_only_seed(0.0);
    req.budget = kSearchBudgetQuick;
    // Decaying plucks: their crest falls steadily with drive, so the drive
    // is findable from the crest alone (a steady sine's crest barely moves).
    for (int i = 0; i < 4800; ++i)
        req.di.samples.push_back(float(0.5 * std::exp(-double(i % 1200) / 150.0) * std::sin(0.05 * i)));
    FakeChainRenderer renderer;
    FakeFeatureExtractor extractor;
    MonoBuffer out;
    std::string error;
    renderer.render(saturator_only_seed(kTrueDrive), req.di, out, error);
    extractor.extract(out, req.profile, req.reference, error);
    return req;
}

SearchResult run(const SearchRequest& req) {
    FakeChainRenderer renderer;
    FakeFeatureExtractor extractor;
    FakeDescentSearcher searcher;
    RecordingProgress progress;
    SearchResult r;
    std::string error;
    check(searcher.search(req, renderer, extractor, progress, r, error), "the fake search runs");
    check(renderer.renders == r.evaluations, "every evaluation is one render");
    return r;
}

Verdict verdict(const SearchResult& r) {
    Verdict v = Verdict::Green;
    for (const auto& f : r.proposal.residuals)
        if (int(f.verdict) > int(v)) v = f.verdict;
    return r.proposal.residuals.empty() ? Verdict::Red : v;
}

bool identical(const SearchResult& a, const SearchResult& b) {
    if (a.evaluations != b.evaluations || a.cost != b.cost || a.stopped_at_budget != b.stopped_at_budget ||
        a.proposal.steps.size() != b.proposal.steps.size() ||
        a.proposal.residuals.size() != b.proposal.residuals.size())
        return false;
    for (std::size_t i = 0; i < a.proposal.residuals.size(); ++i)
        if (a.proposal.residuals[i].distance != b.proposal.residuals[i].distance) return false;
    for (std::size_t i = 0; i < a.proposal.steps.size(); ++i) {
        const auto& x = a.proposal.steps[i].params;
        const auto& y = b.proposal.steps[i].params;
        if (x.size() != y.size()) return false;
        for (std::size_t j = 0; j < x.size(); ++j)
            if (x[j].id != y[j].id || x[j].value != y[j].value) return false;
    }
    return true;
}

void test_heads() {
    PredictorHead h = PredictorHead::Vocal;
    InstrumentProfile p = guitar_profile();
    check(head_for(p, h) && h == PredictorHead::Guitar, "guitar profile -> guitar head");
    p.cls = InstrumentClass::Kick;
    check(head_for(p, h) && h == PredictorHead::Drums, "kick -> drums head");
    p.cls = InstrumentClass::Snare;
    check(head_for(p, h) && h == PredictorHead::Drums, "snare -> drums head");
    check(std::string(predictor_head_name(PredictorHead::Vocal)) == "vocal", "head names are stable");
}

void test_fallbacks_are_the_plain_search() {
    const SearchRequest plain = known_answer_request();
    const SearchResult baseline = run(plain);

    WarmStartOutcome o;
    FakeParamPredictor good(kTrueDrive, 1.0);
    SearchRequest off = plain;
    off.warm_start = resolve_warm_start(WarmStartMode::Off, &good, off.profile, off.reference, o);
    check(!off.warm_start && !o.used && good.calls == 0, "off never calls the predictor");
    check(warm_start_line(o) == "warm_start: none (off)", "off is reported");
    check(identical(run(off), baseline), "off is bit-identical to the search without the hook");

    FailingParamPredictor failing;
    SearchRequest failed = plain;
    failed.warm_start = resolve_warm_start(WarmStartMode::Auto, &failing, failed.profile, failed.reference, o);
    check(!failed.warm_start && failing.calls == 1, "a failing predictor gives no warm start");
    check(warm_start_line(o) == "warm_start: none (missing model)", "the failure reason is reported");
    check(identical(run(failed), baseline), "a failed prediction is the plain search");

    SearchRequest none = plain;
    none.warm_start = resolve_warm_start(WarmStartMode::Auto, nullptr, none.profile, none.reference, o);
    check(!none.warm_start && o.reason == "no model", "no installed model falls back");
}

void test_invalid_predictions_refused() {
    const InstrumentProfile g = guitar_profile();
    std::string error;
    WarmStart w;
    w.seed = saturator_only_seed(10.0);
    w.model_id = "m/1";
    check(warm_start_valid(w, g, error), "a profile-shaped prediction is valid");
    WarmStart bad = w;
    bad.model_id.clear();
    check(!warm_start_valid(bad, g, error), "no model id is refused");
    bad = w;
    bad.seed.steps.push_back({StepTarget::Track, "", "reverb", {}, "", "", {}});
    check(!warm_start_valid(bad, g, error), "a plugin outside the profile is refused");
    bad = w;
    bad.step_scale = {0.1};
    check(!warm_start_valid(bad, g, error), "a step scale of the wrong length is refused");
    bad = w;
    bad.step_scale.assign(g.params.size(), 0.1);
    check(warm_start_valid(bad, g, error), "a full step scale is valid");
    bad.step_scale[0] = 0.0;
    check(!warm_start_valid(bad, g, error), "a zero step is refused");
    bad = w;
    bad.seed.steps[1].params[0].value = std::numeric_limits<double>::quiet_NaN();
    check(!warm_start_valid(bad, g, error), "a NaN parameter is refused");

    // P1 review: a seed with no steps, a parameter outside its row's range.
    bad = w;
    bad.seed.steps.clear();
    check(!warm_start_valid(bad, g, error) && error == "empty seed chain", "an empty seed chain is refused");
    bad = w;
    bad.seed.steps[1].params[0].value = 36.5;
    check(!warm_start_valid(bad, g, error) && error.find("outside its range") != std::string::npos,
          "a drive above the row's max is refused");
    bad.seed.steps[1].params[0].value = -0.5;
    check(!warm_start_valid(bad, g, error), "a drive below the row's min is refused");
    bad.seed.steps[1].params[0].value = 36.0;
    check(warm_start_valid(bad, g, error), "a value at the row's edge is valid");
}

void test_static_seed_shape() {
    const InstrumentProfile g = guitar_profile();
    const ChainProposal stat = saturator_only_seed(12.0);
    std::string error;
    WarmStart w;
    w.seed = saturator_only_seed(30.0);
    w.model_id = "m/1";
    check(warm_start_valid(w, g, error, &stat), "same steps and ids as the static seed: valid");
    WarmStart bad = w;
    bad.seed.steps[1].params.push_back({"unheard_of", 1.0});
    check(!warm_start_valid(bad, g, error, &stat), "a parameter id the static seed does not carry is refused");
    check(warm_start_valid(bad, g, error), "without the static seed that id cannot be judged");
    bad = w;
    bad.seed.steps.pop_back();
    check(!warm_start_valid(bad, g, error, &stat), "a different number of steps is refused");
    bad = w;
    std::swap(bad.seed.steps[0], bad.seed.steps[1]);
    check(!warm_start_valid(bad, g, error, &stat), "steps in another order are refused");

    WarmStartOutcome o;
    FakeParamPredictor off_shape(30.0, 0.0);
    SearchRequest req = known_answer_request();
    ChainProposal other = saturator_only_seed(12.0);
    other.steps.pop_back();
    check(!resolve_warm_start(WarmStartMode::Auto, &off_shape, req.profile, req.reference, o, &other) && !o.used &&
              o.reason.rfind("invalid prediction: ", 0) == 0,
          "resolve_warm_start passes the static seed on");
}

void test_warm_start_saves_evaluations() {
    const SearchRequest plain = known_answer_request();
    const SearchResult baseline = run(plain);

    WarmStartOutcome o;
    FakeParamPredictor good(kTrueDrive, 1.0);
    SearchRequest warm = plain;
    warm.warm_start = resolve_warm_start(WarmStartMode::Auto, &good, warm.profile, warm.reference, o);
    check(warm.warm_start.has_value() && o.used && good.last_head == PredictorHead::Guitar, "the prediction is used");
    check(warm_start_line(o) == "warm_start: model fake-predictor/1", "the model is reported");
    check(plain.seed.steps.size() == warm.seed.steps.size(), "the static seed stays in the request");
    const SearchResult r = run(warm);
    check(verdict(baseline) == Verdict::Green, "the plain fake search reaches green");
    check(verdict(r) == verdict(baseline), "the warm start reaches the same verdict");
    check(r.evaluations < baseline.evaluations, "the warm start needs fewer evaluations");
    std::printf("evaluations: plain %d, warm %d\n", baseline.evaluations, r.evaluations);
}

void test_shared_schema() {
    FeatureSet s = make_feature_set({"dynamics"});
    s.families[0].values[0].values[0] = 7.5;
    s.families[0].values[0].valid = true;
    const auto v = feature_vector(s);
    std::size_t expect = 0;
    for (const auto& fv : s.families[0].values) expect += fv.values.size() + 1;
    check(v.size() == expect, "one slot per number plus a validity flag per value");
    check(v[0] == 7.5 && v[1] == 1.0, "a valid value then its flag");
    check(v[2] == 0.0 && v[v.size() - 1] == 0.0, "an invalid value is zero with flag zero");

    for (const auto& p : guitar_profile().params)
        for (double u : {0.0, 0.25, 0.5, 1.0}) {
            const double back = normalise_param(p, denormalise(p, u));
            if (p.choices <= 1) check(std::fabs(back - u) < 1e-9, "normalise inverts denormalise");
        }
}

}  // namespace

int main() {
    test_heads();
    test_fallbacks_are_the_plain_search();
    test_invalid_predictions_refused();
    test_static_seed_shape();
    test_warm_start_saves_evaluations();
    test_shared_schema();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("analyze_param_predictor_contract: ok\n");
    return 0;
}
