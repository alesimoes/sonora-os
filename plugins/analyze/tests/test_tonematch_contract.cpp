// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch contract (ADR-0309): a feature set, a chain proposal and a
// report round-trip through JSON; the strict parsers refuse unknown keys,
// wrong lengths, foreign plugins and unknown families; the metric and the
// verdict bands follow the ADR's table; a class without its profile is
// refused, never treated as guitar; and the fakes run end to end.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/tone_search_fakes.h"
#include "sonora/analyze/tonematch_report.h"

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
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

// Quarter steps: exact in float, so round trips compare exactly.
FeatureSet sample_features(double offset) {
    FeatureSet s = make_feature_set(guitar_profile().families);
    double x = offset;
    for (auto& f : s.families)
        for (auto& v : f.values) {
            for (double& d : v.values) d = (x += 0.25);
            v.valid = true;
        }
    return s;
}

bool same(const FeatureSet& a, const FeatureSet& b) {
    if (a.families.size() != b.families.size()) return false;
    for (std::size_t i = 0; i < a.families.size(); ++i) {
        const auto& fa = a.families[i];
        const auto& fb = b.families[i];
        if (fa.family != fb.family || fa.values.size() != fb.values.size()) return false;
        for (std::size_t j = 0; j < fa.values.size(); ++j)
            if (fa.values[j].id != fb.values[j].id || fa.values[j].valid != fb.values[j].valid ||
                fa.values[j].values != fb.values[j].values)
                return false;
    }
    return true;
}

ChainProposal sample_proposal() {
    ChainProposal p = saturator_only_seed(12.5);
    p.steps[1].params.push_back({"shape", 1.0});
    p.steps[2].params.push_back({"cab_box", 1.0});
    p.steps[2].ir_id = "closed-back-2x12";
    p.residuals.push_back({"spectrum", "fine_db", 1.25, 1.5, Verdict::Green, ""});
    p.residuals.push_back({"harmonics", "levels_db", 7.0, 3.0, Verdict::Red, "residual beyond reach of the chain"});
    return p;
}

void test_registry_and_profile() {
    const InstrumentProfile g = guitar_profile();
    for (const auto& name : g.families) check(find_family_spec(name) != nullptr, "every guitar family is registered");
    for (const auto& t : g.tolerances) {
        const FeatureFamilySpec* spec = find_family_spec(t.family);
        bool found = false;
        if (spec)
            for (const auto& v : spec->values) found = found || t.value == v.id;
        check(found && t.tolerance > 0.0, "every tolerance names a registered value, positive");
    }
    for (const auto& p : g.params) check(g.allows_plugin(p.plugin_id), "every searchable param is on the chain");
    check(!g.allows_plugin("reverb"), "guitar chain refuses a plugin outside its template");
    InstrumentProfile out;
    std::string error;
    InstrumentClass c;
    check(parse_instrument_class("kick", c) && c == InstrumentClass::Kick, "kick parses");
    check(!parse_instrument_class("bass", c), "an unknown class is refused");
    check(instrument_profile(InstrumentClass::Snare, out, error) && out.cls == InstrumentClass::Snare &&
              out.chain_template.size() == 6,
          "the snare profile is live (ADR-0325)");
    const SearchParam shape{"saturator", "shape", 0.0, 2.0, false, 3};
    check(denormalise(shape, 0.4) == 1.0 && denormalise(shape, 2.0) == 2.0, "choices round and clamp");
    const SearchParam freq{"eq", "bell1_freq", 20.0, 20000.0, true, 0};
    check(std::fabs(denormalise(freq, 0.5) - std::sqrt(20.0 * 20000.0)) < 1e-6, "log params map geometrically");
}

void test_metric() {
    check(feature_distance(FeatureMetric::RmsMeanRemoved, {0, 1, 2}, {5, 6, 7}) == 0.0, "spectrum ignores level");
    check(feature_distance(FeatureMetric::Euclidean, {0, 0}, {3, 4}) == 5.0, "euclidean");
    check(feature_distance(FeatureMetric::MaxAbs, {0, 0, 0}, {1, -4, 2}) == 4.0, "max abs");
    check(feature_distance(FeatureMetric::Relative, {100}, {120}) == 0.2, "relative");
    check(std::isnan(feature_distance(FeatureMetric::Abs, {1}, {1, 2})), "length mismatch is NaN");
    check(verdict_for(1.5, 1.5) == Verdict::Green && verdict_for(3.0, 1.5) == Verdict::Amber &&
              verdict_for(3.1, 1.5) == Verdict::Red && verdict_for(std::nan(""), 1.0) == Verdict::Red,
          "verdict bands: <=1x green, <=2x amber, else red");
    FeatureSet ref = sample_features(0.0), ours = sample_features(0.0);
    ours.families[3].values[0].valid = false;  // dynamics.crest_db unmeasured
    const auto res = feature_residuals(guitar_profile(), ref, ours);
    check(res.size() == guitar_tolerances().size() - 1, "an invalid value is skipped, not judged");
    check(search_cost(guitar_profile(), res) == 0.0, "identical features cost nothing");
}

void test_feature_set_json() {
    const FeatureSet s = sample_features(1.0);
    std::string text, error;
    check(sonora::json::write(feature_set_json(s), text, error), "feature set is written");
    FeatureSet back;
    check(parse_feature_set(text, back, error) && same(s, back), "feature set round-trips");
    check(!parse_feature_set(replace(text, "\"fizz\"", "\"vibe\""), back, error), "unknown family refused");
    check(!parse_feature_set(replace(text, "\"flatness\"", "\"sparkle\""), back, error), "unknown value refused");
    check(!parse_feature_set(replace(text, "\"schema\": 1", "\"schema\": 2"), back, error), "other schema refused");
    check(!parse_feature_set(replace(text, "\"valid\": true", "\"valid\": true, \"x\": 1"), back, error),
          "unknown key refused");
    std::string shorter = replace(text, "[1.25, ", "[");
    check(!parse_feature_set(shorter, back, error), "wrong length refused");
}

void test_proposal_json() {
    const ChainProposal p = sample_proposal();
    const std::vector<std::string> allowed = guitar_profile().chain_template;
    std::string text, error;
    check(proposal_valid(p, allowed, error), "sample proposal is valid");
    check(sonora::json::write(chain_proposal_json(p), text, error), "proposal is written");
    ChainProposal back;
    sonora::json::Value root;
    check(tonematch_json::parse_root(text, root, "proposal", error), "written proposal is JSON");
    check(parse_chain_proposal(root, allowed, back, error), "proposal parses back");
    check(back.steps.size() == 4 && back.steps[1].params.size() == 2 && back.steps[1].params[0].value == 12.5 &&
              back.steps[2].ir_id == p.steps[2].ir_id && back.residuals.size() == 2 &&
              back.residuals[1].verdict == Verdict::Red && back.residuals[1].note == p.residuals[1].note,
          "proposal round trip keeps steps and residuals");
    check(!parse_chain_proposal(root, {"eq", "cab"}, back, error), "a plugin outside the allow-list is refused");

    ChainProposal bad = p;
    bad.residuals[0].verdict = Verdict::Red;
    check(!proposal_valid(bad, allowed, error), "a verdict its numbers do not give is refused");
    bad = p;
    bad.steps[0].capture_id = "crunch";
    check(!proposal_valid(bad, allowed, error), "a capture off the amp is refused");
    bad = p;
    bad.steps[0].target = StepTarget::Bus;
    check(!proposal_valid(bad, allowed, error), "a bus step without its bus is refused");
    bad = p;
    bad.steps[0].send_db = -6.0;
    check(!proposal_valid(bad, allowed, error), "a send level on a track step is refused");

    // Vocal Glue's shape: a reverb on a new aux with a send, its own allow-list.
    ChainProposal aux;
    aux.steps.push_back({StepTarget::NewAux, "vocal-space", "reverb", {{"decay", 1.0}}, "", "", -12.0});
    check(proposal_valid(aux, {"reverb", "delay"}, error), "an aux step with a send is valid for its pass");
}

void test_report_and_fakes() {
    // Fakes end to end: the seed chain rendered, measured and judged.
    const InstrumentProfile g = guitar_profile();
    SearchRequest req;
    req.profile = g;
    req.seed = saturator_only_seed(6.0);
    req.budget = kSearchBudgetQuick;
    for (int i = 0; i < 4800; ++i) req.di.samples.push_back(float(0.5 * std::sin(0.05 * i)));
    req.reference = make_feature_set(g.families);
    req.reference.families[3].values[0] = {"crest_db", {3.0}, true};
    FakeChainRenderer renderer;
    FakeFeatureExtractor extractor;
    FakeToneSearcher searcher;
    RecordingProgress progress;
    SearchResult result;
    std::string error;
    check(searcher.search(req, renderer, extractor, progress, result, error), "fake search runs");
    check(renderer.renders == 1 && result.evaluations == 1 && progress.calls == 1, "one evaluation reported");
    check(result.proposal.residuals.size() == 1 && result.proposal.residuals[0].value == "crest_db",
          "only the measured value is judged");
    RecordingProgress cancelled;
    cancelled.cancel_now = true;
    check(searcher.search(req, renderer, extractor, cancelled, result, error) && result.cancelled &&
              renderer.renders == 1,
          "a cancelled search renders nothing and says so");

    TonematchReport r;
    r.reference = "my reference take.wav";
    r.region_start_s = 12.0;
    r.region_end_s = 32.0;
    r.evaluations = 60;
    r.budget = 60;
    r.stopped_at_budget = true;
    r.message = kNoCapturesMessage;
    r.reference_features = sample_features(0.0);
    r.result_features = sample_features(0.5);
    r.proposal = sample_proposal();
    std::string text;
    check(tonematch_report_to_json(r, text, error), "report is written");
    TonematchReport back;
    check(parse_tonematch_report(text, back, error), "report parses back");
    check(back.reference == r.reference && back.region_end_s == 32.0 && back.isolate == IsolateMode::Hpss &&
              back.stopped_at_budget && back.message == kNoCapturesMessage &&
              same(back.result_features, r.result_features) && back.proposal.steps.size() == 4,
          "report round trip");
    check(!parse_tonematch_report(replace(text, "\"guitar\"", "\"kick\""), back, error),
          "a report of a class without a profile is refused");
    check(!parse_tonematch_report(replace(text, "\"hpss\"", "\"cloud\""), back, error), "unknown isolate refused");
    check(!parse_tonematch_report(replace(text, "\"hits_used\": 0,", ""), back, error), "missing key refused");
    check(!parse_tonematch_report(replace(text, "\"saturator\"", "\"reverb\""), back, error),
          "a step outside the class's chain is refused");
    r.region_end_s = r.region_start_s;
    check(!tonematch_report_to_json(r, text, error), "an empty region is not written");
}

}  // namespace

int main() {
    test_registry_and_profile();
    test_metric();
    test_feature_set_json();
    test_proposal_json();
    test_report_and_fakes();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("analyze_tonematch_contract: ok");
    return 0;
}
