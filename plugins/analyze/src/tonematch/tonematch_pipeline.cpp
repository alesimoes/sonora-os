// SPDX-License-Identifier: GPL-3.0-or-later
#include "tonematch_pipeline.h"

#include "tone_audio.h"
#include "tone_extractor.h"

namespace sonora::analyze::tonematch {
namespace {

ProposalStep track_step(const char* plugin, std::vector<ProposalParam> params) {
    ProposalStep s;
    s.plugin_id = plugin;
    s.params = std::move(params);
    return s;
}

const char* note_for(Verdict v, const std::string& family, bool captures_installed) {
    if (v == Verdict::Green) return "";
    if (v == Verdict::Amber) return "close, not within the tolerance";
    if (family == "harmonics" && !captures_installed)
        return "residual beyond reach of the saturator-only chain (no captures installed)";
    return "residual beyond reach of the chain";
}

std::string unjudged_rows(const InstrumentProfile& p, const FeatureSet& ref, const FeatureSet& ours) {
    std::string s;
    for (const auto& t : p.tolerances) {
        const FeatureValue* r = ref.find(t.family, t.value);
        const FeatureValue* o = ours.find(t.family, t.value);
        if (r && o && r->valid && o->valid) continue;
        s += (s.empty() ? "" : ", ") + t.family + "." + t.value;
    }
    return s;
}

}  // namespace

ChainProposal guitar_seed_chain(const InstrumentProfile&) {
    ChainProposal c;
    c.steps.push_back(track_step("eq", {{"bell1_gain", 0.0}, {"bell3_gain", 0.0}, {"bell2_on", 0.0}, {"bell4_on", 0.0}}));
    c.steps.push_back(track_step("saturator", {{"drive", 12.0},
                                              {"shape", 0.0},
                                              {"mode", 0.0},
                                              {"focus", 3000.0},
                                              {"tone", 0.0},
                                              {"quality", kSaturatorQuality}}));
    c.steps.push_back(track_step("eq", {{"bell1_freq", 250.0},
                                       {"bell1_gain", 0.0},
                                       {"bell2_freq", 1000.0},
                                       {"bell2_gain", 0.0},
                                       {"bell3_freq", 3000.0},
                                       {"bell3_gain", 0.0},
                                       {"bell4_freq", 8000.0},
                                       {"bell4_gain", 0.0}}));
    return c;
}

void finalise_residuals(const InstrumentProfile&, bool captures_installed, ChainProposal& proposal) {
    for (auto& r : proposal.residuals) {
        r.distance = static_cast<float>(r.distance);
        r.tolerance = static_cast<float>(r.tolerance);
        r.verdict = verdict_for(r.distance, r.tolerance);
        r.note = note_for(r.verdict, r.family, captures_installed);
    }
}

bool run_tonematch(const PipelineInput& in, ChainRenderer& renderer, ToneSearcher& searcher, SearchProgress& progress,
                   TonematchReport& report, bool& cancelled, std::string& error) {
    cancelled = false;
    ToneFeatureExtractor ref_extractor, cand_extractor;
    FeatureSet reference;
    if (!ref_extractor.extract(in.reference, in.profile, reference, error)) return false;

    MonoBuffer di48;
    if (!resample_mono(in.di, kAnalysisRate, di48, error)) return false;
    const std::size_t keep = static_cast<std::size_t>(kSearchDiSeconds * kAnalysisRate);
    if (di48.samples.size() > keep) di48.samples.resize(keep);
    cand_extractor.set_note_hint(di_note_hint(di48));

    SearchRequest req;
    req.profile = in.profile;
    req.reference = reference;
    req.di = std::move(di48);
    req.seed = guitar_seed_chain(in.profile);
    std::string model_note;
    if (in.model) {
        ChainProposal predicted = req.seed;
        if (in.model->predict_seed(reference, in.profile, predicted, model_note)) req.seed = std::move(predicted);
        else model_note = std::string("model '") + in.model->name() + "' not used: " + model_note;
    }
    std::optional<WarmStartReport> warm_report;
    if (in.warm_mode) {
        WarmStartReport wr;
        req.warm_start = resolve_warm_start(*in.warm_mode, in.predictor, in.profile, reference, wr.outcome, &req.seed);
        if (const auto* timed = dynamic_cast<const QueryTimed*>(in.predictor)) wr.query_ms = timed->last_query_ms();
        warm_report = std::move(wr);
    }
    req.budget = in.budget;
    req.rng_seed = in.rng_seed;
    SearchResult res;
    if (!searcher.search(req, renderer, cand_extractor, progress, res, error)) return false;
    if (res.cancelled) {
        cancelled = true;
        return true;
    }

    finalise_residuals(in.profile, in.captures_installed, res.proposal);
    TonematchReport r;
    r.cls = in.profile.cls;
    r.reference = in.reference_name;
    r.region_start_s = in.region_start_s;
    r.region_end_s = in.region_end_s;
    r.isolate = in.isolate;
    r.captures_installed = in.captures_installed;
    r.evaluations = res.evaluations;
    r.budget = req.budget;
    r.stopped_at_budget = res.stopped_at_budget;
    r.message = in.captures_installed
                    ? "captures are installed but capture seeding is not available yet; the chain is saturator-only"
                    : kNoCapturesMessage;
    if (!model_note.empty()) r.message += "; " + model_note;
    const std::string unjudged = unjudged_rows(in.profile, reference, res.features);
    if (!unjudged.empty()) r.message += "; not judged (not measurable on one side): " + unjudged;
    r.reference_features = std::move(reference);
    r.result_features = std::move(res.features);
    r.proposal = std::move(res.proposal);
    r.warm_start = std::move(warm_report);
    report = std::move(r);
    return true;
}

}  // namespace sonora::analyze::tonematch
