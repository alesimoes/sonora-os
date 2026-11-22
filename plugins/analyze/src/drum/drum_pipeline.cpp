// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_pipeline.h"

#include "drum_hit_features.h"
#include "drum_hits.h"
#include "sonora/analyze/drum_profiles.h"

namespace sonora::analyze::drum {
namespace {

namespace tmn = sonora::tonematch;

bool hits_of(const char* who, const MonoBuffer& audio, double start_s, InstrumentClass cls, bool mix, HitMap& map,
             std::string& error) {
    ClassHitExtractor ex(mix);
    if (!ex.extract(audio.samples.data(), audio.samples.size(), start_s, cls, map, error)) {
        error = std::string(who) + ": " + error;
        return false;
    }
    if (!has_enough_hits(map)) {
        error = std::string("too few clean hits in ") + who + " (" + std::to_string(map.used()) + " of " +
                std::to_string(kMinCleanHits) + " needed): pick another region" +
                (map.hits.empty() ? "" : " with sparser hits");
        return false;
    }
    return true;
}

int excluded(const HitMap& m) { return static_cast<int>(m.hits.size()) - m.used(); }

}  // namespace

bool run_tonematch_drum(const DrumPipelineInput& in, ChainRenderer& renderer, ToneSearcher& searcher,
                        SearchProgress& progress, DrumPipelineOutput& out, bool& cancelled, std::string& error) {
    cancelled = false;
    if (in.cls == InstrumentClass::Guitar || in.mode == tmn::Mode::Capture) {
        error = "tonematch-drum: the baseline fits kick or snare in mode isolated or mix";
        return false;
    }
    if (in.owner.samples.empty() || in.reference.samples.empty()) {
        error = "tonematch-drum: empty audio";
        return false;
    }
    const bool mix = in.mode == tmn::Mode::Mix;
    DrumPipelineOutput o;
    const MonoBuffer& hit_source = mix && !in.reference_mix.samples.empty() ? in.reference_mix : in.reference;
    if (!hits_of("your track", in.owner, in.owner_start_s, in.cls, false, o.owner_hits, error) ||
        !hits_of("the reference", hit_source, in.reference_start_s, in.cls, mix, o.reference_hits, error))
        return false;

    const InstrumentProfile profile = in.cls == InstrumentClass::Snare ? snare_profile() : kick_profile();
    o.reference_features =
        measure_hits(in.reference.samples, used_onset_samples(o.reference_hits, in.reference_start_s), in.cls);
    const HitReel reel = make_hit_reel(in.owner.samples, used_onset_samples(o.owner_hits, in.owner_start_s), in.cls);
    if (static_cast<int>(reel.onsets.size()) < kMinCleanHits) {
        error = "too few clean hits in your track away from the region's edges: pick another region";
        return false;
    }

    SearchRequest req;
    req.profile = profile;
    req.reference = o.reference_features;
    req.di = reel.audio;
    const FeatureSet owner_before = measure_hits(reel.audio.samples, reel.onsets, in.cls);
    req.seed = drum_seed_chain(in.cls, &o.reference_features, &owner_before);
    req.budget = in.budget;
    req.rng_seed = in.rng_seed;
    DrumFeatureExtractor extractor(in.cls, reel.onsets);
    SearchResult res;
    if (!searcher.search(req, renderer, extractor, progress, res, error)) return false;
    if (res.cancelled) {
        cancelled = true;
        return true;
    }

    // Residuals as written to the report: through a float, with the honest note.
    for (auto& r : res.proposal.residuals) {
        r.distance = static_cast<float>(r.distance);
        r.tolerance = static_cast<float>(r.tolerance);
        r.verdict = verdict_for(r.distance, r.tolerance);
        r.note = r.verdict == Verdict::Green ? "" : r.verdict == Verdict::Amber ? "close, not within the tolerance"
                                                                                 : "residual beyond reach of the chain";
    }
    const DrumVerdict verdict = judge_drum(in.cls, in.mode, in.voice, o.reference_features, res.features);

    TonematchDrumReport& r = o.report;
    r.cls = in.cls;
    r.fit.mode = in.mode;
    r.fit.tier = verdict.tier;
    r.fit.kept = Kept::Chain;  // the baseline is the chain; no network took part
    r.fit.stop = res.stopped_at_budget ? FitStop::Budget : FitStop::GoodEnough;
    r.fit.baseline_score = static_cast<float>(res.cost);
    r.fit.has_model = false;
    r.fit.features = verdict.rows;
    r.hits_used = o.reference_hits.used();
    r.hits_excluded = excluded(o.reference_hits);
    r.voice_enabled = in.voice;
    o.chain = std::move(res.proposal);
    o.result_features = std::move(res.features);
    o.evaluations = res.evaluations;
    out = std::move(o);
    return true;
}

}  // namespace sonora::analyze::drum
