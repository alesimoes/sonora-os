// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mixbalance contract (ADR-0315): features, the target table and a
// proposal round-trip through strict JSON; the hard limits refuse a cut,
// boost, band count, ratio or leader cut beyond them; the target table
// refuses a non-commercial source and a missing flat curve; the residual
// verdicts follow the tolerance table; and the fakes run end to end.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_fakes.h"
#include "sonora/analyze/mix_balance_report.h"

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
MixFeatures sample_features() {
    MixFeatures f;
    f.bus_spectrum.valid = true;
    f.bus_dynamics.valid = true;
    for (std::size_t b = 0; b < kMixBands; ++b) {
        f.bus_spectrum.db[b] = 0.25 * double(b);
        f.bus_dynamics.db[b] = 6.0 + 0.5 * double(b);
    }
    f.crest_valid = true;
    f.crest_db = 12.5;
    f.integrated_lufs = -18.25;
    TrackFeatures bass{"bass", f.bus_spectrum, MixBandSet{}};
    TrackFeatures pad{"pad", f.bus_spectrum, f.bus_dynamics};
    f.tracks = {bass, pad};
    f.masking.push_back({"pad", "bass", 7, 0.5, 4.25});
    return f;
}

ProposalStep eq_step(std::vector<ProposalParam> params) {
    ProposalStep s;
    s.plugin_id = "eq";
    s.params = std::move(params);
    return s;
}

MixBalanceProposal sample_proposal() {
    MixBalanceProposal p;
    p.leader = "vocal";
    TrackChain bass{"bass", {}};
    bass.chain.steps.push_back(eq_step({{"bell1_freq", 220.0}, {"bell1_gain", -3.0}, {"hpf_freq", 40.0}}));
    p.tracks.push_back(bass);
    p.bus.steps.push_back(eq_step({{"low_shelf_gain", -1.5}, {"high_shelf_gain", 1.0}}));
    ProposalStep mb;
    mb.plugin_id = "multiband";
    mb.params = {{"b2_ratio", 2.0}, {"b2_threshold", -24.0}, {"b2_makeup", 1.5}};
    p.bus.steps.push_back(mb);
    p.residuals.push_back({"band_balance", "bus", 1.25, 2.0, Verdict::Green, ""});
    p.residuals.push_back({"masking", "bass", 2.5, 1.25, Verdict::Amber, "contested band not cleared"});
    p.diff.push_back("Bass: EQ -3.0 dB @ 220 Hz - unmasks Pad");
    return p;
}

void test_features_round_trip() {
    const MixFeatures f = sample_features();
    std::string text, error;
    check(sonora::json::write(mix_features_json(f), text, error), "features write");
    sonora::json::Value root;
    MixFeatures back;
    check(tonematch_json::parse_root(text, root, "t", error) && parse_mix_features(root, back, error),
          "features parse");
    check(back.tracks.size() == 2 && back.masking.size() == 1 && back.masking[0].contested_db == 4.25 &&
              back.bus_dynamics.db[3] == 7.5 && back.crest_db == 12.5 && !back.tracks[0].dynamics.valid,
          "features round trip exactly");
    auto refuses = [](const std::string& t) {
        sonora::json::Value r;
        MixFeatures o;
        std::string e;
        return !tonematch_json::parse_root(t, r, "t", e) || !parse_mix_features(r, o, e);
    };
    check(refuses(replace(text, "\"crest_db\"", "\"crest\"")), "unknown key refused");
    check(refuses(replace(text, "\"maskee\": \"bass\"", "\"maskee\": \"drums\"")), "cell naming an unlisted track refused");
    check(refuses(replace(text, "\"band\": 7", "\"band\": 41")), "masking band out of range refused");
    check(refuses(replace(text, "\"track_id\": \"pad\"", "\"track_id\": \"bass\"")), "duplicate track refused");
    check(refuses(replace(text, "[0.0, ", "[")), "a band array not of 8 refused");
    check(masking_band_low_hz(0) > 20.0 && masking_band_high_hz(kMaskingBands - 1) > 20000.0 &&
              masking_band_high_hz(kMaskingBands - 1) < 21000.0,
          "ERB bands cover the audible range");
}

const char* kTable = R"({"schema":1,"provisional":true,"sources":[],"curves":[
 {"genre":"flat","spectrum_db":[0,0,0,0,0,0,0,0],"dynamics_db":[6,6,6,6,6,6,6,6],"crest_db":12},
 {"genre":"rock","spectrum_db":[3,2,1,0,-1,-2,-3,-4],"dynamics_db":[6,6,6,6,6,6,6,6],"crest_db":10}]})";

void test_targets() {
    sonora::json::Value root;
    MixTargetTable t;
    std::string error;
    check(tonematch_json::parse_root(kTable, root, "t", error) && parse_mix_targets(root, t, error),
          "provisional table parses");
    MixBandArray tilted{};
    for (std::size_t b = 0; b < kMixBands; ++b) tilted[b] = 10.0 - 1.0 * double(b);
    MixTarget target;
    check(resolve_mix_target(t, MixGenre::Auto, tilted, target, error) && target.curve.genre == MixGenre::Rock &&
              target.provisional,
          "auto picks the nearest curve and keeps the provisional label");
    check(!resolve_mix_target(t, MixGenre::Jazz, tilted, target, error), "a genre the table lacks is refused");
    check(band_max_deviation(tilted, tilted) == 0.0, "distance is zero on itself");
    MixBandArray offset = tilted;
    for (double& v : offset) v += 5.0;
    check(band_max_deviation(tilted, offset) == 0.0, "distance ignores level");
    auto refuses = [](const std::string& text) {
        sonora::json::Value r;
        MixTargetTable o;
        std::string e;
        return !tonematch_json::parse_root(text, r, "t", e) || !parse_mix_targets(r, o, e);
    };
    const std::string base = kTable;
    check(refuses(replace(base, "\"sources\":[]", "\"sources\":[{\"name\":\"set\",\"licence\":\"CC-BY-NC-4.0\"}]")),
          "a non-commercial source is refused");
    check(refuses(replace(base, "\"provisional\":true", "\"provisional\":false")),
          "measured curves without sources are refused");
    check(refuses(replace(base, "\"genre\":\"flat\"", "\"genre\":\"rock\"")), "duplicate genre / missing flat refused");
    check(refuses(replace(base, "\"genre\":\"rock\"", "\"genre\":\"auto\"")), "auto is not a table curve");
    MixGenre g;
    check(parse_mix_genre("hip-hop", g) && g == MixGenre::HipHop && !parse_mix_genre("grunge", g), "genre names");
}

bool valid(const MixBalanceProposal& p) {
    std::string e;
    return mix_proposal_valid(p, MixLimits{}, e);
}

void test_proposal_limits() {
    check(valid(sample_proposal()), "the sample proposal is within limits");
    check(MixBalanceProposal{}.empty() && !sample_proposal().empty(), "empty = nothing to do");
    MixBalanceProposal p = sample_proposal();
    p.tracks[0].chain.steps[0].params[1].value = -6.5;
    check(!valid(p), "a track cut past 6 dB is refused");
    p = sample_proposal();
    p.tracks[0].chain.steps[0].params[1].value = 3.5;
    check(!valid(p), "a track boost past 3 dB is refused");
    p = sample_proposal();
    p.bus.steps[0].params[0].value = -3.5;
    check(!valid(p), "a bus eq band past 3 dB is refused");
    p = sample_proposal();
    p.tracks[0].chain.steps[0].params = {
        {"bell1_gain", -1}, {"bell2_gain", -1}, {"bell3_gain", -1}, {"low_shelf_gain", -1}};
    check(!valid(p), "four gain bands on a track are refused");
    p = sample_proposal();
    p.bus.steps[1].params[0].value = 3.0;
    check(!valid(p), "a multiband ratio past 2.5:1 is refused");
    p = sample_proposal();
    p.bus.steps.push_back(eq_step({}));
    check(!valid(p), "a second eq on one strip is refused");
    p = sample_proposal();
    p.tracks[0].chain.steps[0].plugin_id = "compressor";
    check(!valid(p), "a plugin outside eq/multiband is refused");
    p = sample_proposal();
    p.leader = "bass";
    check(!valid(p), "the leader is never cut");
    p = sample_proposal();
    p.tracks.push_back(p.tracks[0]);
    check(!valid(p), "a track twice is refused");
    p = sample_proposal();
    p.residuals.push_back({"stereo_width", "bus", 0.0, 1.0, Verdict::Green, ""});
    check(!valid(p), "a residual family outside the metric is refused");
    p = sample_proposal();
    p.bus.steps[0].target = StepTarget::NewAux;
    check(!valid(p), "a step goes on its own strip only");
}

void test_report_round_trip() {
    MixBalanceReport r;
    r.target = "rock";
    r.region_start_s = 10.0;
    r.region_end_s = 70.0;
    r.evaluations = 42;
    r.before = sample_features();
    r.after = sample_features();
    r.proposal = sample_proposal();
    std::string text, error;
    check(write_mix_balance_report(r, text, error), "report write");
    MixBalanceReport back;
    check(parse_mix_balance_report(text, MixLimits{}, back, error), "report parse");
    std::string again;
    check(write_mix_balance_report(back, again, error) && again == text, "report round trip is byte-exact");
    MixBalanceReport o;
    check(!parse_mix_balance_report(replace(text, "\"target\": \"rock\"", "\"target\": \"reference\""), MixLimits{}, o,
                                    error),
          "a reference target without its file is refused");
    check(!parse_mix_balance_report(replace(text, "\"pass\": \"mixbalance\"", "\"pass\": \"tonematch\""), MixLimits{}, o,
                                    error),
          "another pass is refused");
    check(!parse_mix_balance_report(replace(text, "\"value\": -3.0", "\"value\": -9.0"),
                                    MixLimits{}, o, error),
          "a report whose proposal breaks the limits is refused");
}

void test_residuals() {
    MixTarget target;
    target.curve.crest_db = 12.0;
    target.curve.dynamics_db.fill(6.0);
    MixFeatures before = sample_features();
    MixFeatures after = before;
    after.masking[0].contested_db = 1.0;  // 4.25 -> 1.0: improved 3.25 dB
    after.integrated_lufs = before.integrated_lufs + 0.25;
    const auto r = mix_residuals(target, MixTolerances{}, "", before, after);
    auto find = [&r](const char* family) -> const FeatureResidual* {
        for (const auto& x : r)
            if (x.family == family) return &x;
        return nullptr;
    };
    check(find("masking") && find("masking")->verdict == Verdict::Green, "a 3.25 dB masking drop is green");
    check(find("loudness") && find("loudness")->verdict == Verdict::Green, "0.25 LU is within the loudness tolerance");
    check(find("band_dynamics") && find("band_dynamics")->verdict != Verdict::Green &&
              !find("band_dynamics")->note.empty(),
          "3.5 dB from the range target is not green, with a note");
    after.masking[0].contested_db = 4.0;
    const auto unimproved = mix_residuals(target, MixTolerances{}, "", before, after);
    for (const auto& x : unimproved)
        if (x.family == "masking") check(x.verdict != Verdict::Green, "an unimproved masking cell is not green");
    const auto led = mix_residuals(target, MixTolerances{}, "bass", before, after);
    bool masked = false;
    for (const auto& x : led) masked = masked || x.family == "masking";
    check(!masked, "the leader is not judged for masking");
}

class Progress final : public SearchProgress {
public:
    void on_evaluation(int, int, double, const std::vector<FeatureResidual>&) override { ++calls; }
    bool cancelled() const override { return false; }
    int calls = 0;
};

void test_fakes_end_to_end() {
    MixSearchRequest req;
    for (int i = 0; i < 2; ++i) {
        MixTrackInput t;
        t.track_id = i == 0 ? "bass" : "pad";
        t.audio.samples.resize(4800);
        for (std::size_t k = 0; k < t.audio.samples.size(); ++k)
            t.audio.samples[k] = float((i == 0 ? 0.5 : 0.3) * std::sin(0.01 * double(k) * (i + 1)));
        req.tracks.push_back(t);
    }
    FakeMixRenderer renderer;
    FakeMixFeatureExtractor extractor;
    FakeMixBalanceSearcher searcher;
    Progress progress;
    MixSearchResult out;
    std::string error;
    check(searcher.search(req, renderer, extractor, progress, out, error), "fake search succeeds");
    check(out.evaluations == 1 && progress.calls == 1 && out.proposal.empty(), "fake search evaluates once");
    check(out.before.masking.size() == 1 && out.before.masking[0].maskee == "pad", "the quieter track yields");
    check(valid(out.proposal), "the fake's proposal is valid");
    MixBalanceProposal gain;
    gain.bus.steps.push_back(eq_step({{"output", -6.0}}));
    std::vector<MonoBuffer> tracks;
    MonoBuffer bus, plain;
    check(renderer.render(gain, req.tracks, tracks, bus, error), "renders with a bus chain");
    check(renderer.render(MixBalanceProposal{}, req.tracks, tracks, plain, error), "renders the plain sum");
    check(std::fabs(bus.samples[100] - 0.5f * plain.samples[100]) < 1e-3f, "the bus chain applies after the sum");
    MixSearchRequest none;
    check(!searcher.search(none, renderer, extractor, progress, out, error), "no tracks is a failure");
}

}  // namespace

int main() {
    test_features_round_trip();
    test_targets();
    test_proposal_limits();
    test_report_round_trip();
    test_residuals();
    test_fakes_end_to_end();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("analyze_mixbalance_contract: ok");
    return 0;
}
