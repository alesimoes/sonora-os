// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch search seams (ADR-0309 §4): render the operator's DI
// through a candidate chain of our own native processors offline, measure
// it, compare with the reference, move the chain's parameters. Each step is
// an interface so the search, the command and the UI are tested with fakes
// (tone_search_fakes.h) and the real renderer, extractor and CMA-ES
// searcher (PR-B) slot in without touching callers.
//
// Offline only (sonora-analyze): allocates; the real renderer drives the
// processors through the plugin SDK the way the host does, but on this
// process's own thread, never inside a host's `process`.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/analyze/warm_start.h"

namespace sonora::analyze {

// CMA-ES budget (ADR-0309 §4): population 12, at most 400 evaluations; 60
// under SONORA_DSP_QUICK. The seed is fixed so a report is reproducible.
constexpr int kSearchPopulation = 12;
constexpr int kSearchBudget = 400;
constexpr int kSearchBudgetQuick = 60;
constexpr std::uint64_t kSearchSeed = 0x5eed0309u;

struct MonoBuffer {
    std::vector<float> samples;
    double sample_rate = 48000.0;
};

class ChainRenderer {
public:
    virtual ~ChainRenderer() = default;
    // Render `di` through `chain`'s steps on the track (aux/bus steps are
    // not part of a tonematch render). Latency is compensated: out[i] lines
    // up with di[i]. Same length and rate as `di`.
    virtual bool render(const ChainProposal& chain, const MonoBuffer& di, MonoBuffer& out, std::string& error) = 0;
};

class FeatureExtractor {
public:
    virtual ~FeatureExtractor() = default;
    // The families `profile` lists, in its order; a value it cannot measure
    // stays invalid. The input is already loudness-normalised and mono.
    virtual bool extract(const MonoBuffer& audio, const InstrumentProfile& profile, FeatureSet& out,
                         std::string& error) = 0;
};

class SearchProgress {
public:
    virtual ~SearchProgress() = default;
    // After each evaluation; `best` holds the best residuals so far.
    virtual void on_evaluation(int evaluation, int budget, double best_cost,
                               const std::vector<FeatureResidual>& best) = 0;
    // Polled between evaluations; true stops the search with what it has.
    virtual bool cancelled() const = 0;
};

struct SearchRequest {
    InstrumentProfile profile;
    FeatureSet reference;
    MonoBuffer di;
    ChainProposal seed;  // the starting chain (ADR-0072 suggestion, or saturator-only)
    int budget = kSearchBudget;
    std::uint64_t rng_seed = kSearchSeed;
    // ADR-0310: when set, the search starts from `warm_start->seed` instead
    // of `seed`; unset is exactly the search without a predictor.
    std::optional<WarmStart> warm_start;
};

struct SearchResult {
    ChainProposal proposal;  // best chain, residuals filled
    FeatureSet features;     // of the DI through `proposal`
    double cost = 0.0;
    int evaluations = 0;
    bool stopped_at_budget = false;
    bool cancelled = false;
};

class ToneSearcher {
public:
    virtual ~ToneSearcher() = default;
    // false only on a failure (renderer or extractor error, empty DI); a
    // search that ends red is a success with honest residuals.
    virtual bool search(const SearchRequest& request, ChainRenderer& renderer, FeatureExtractor& extractor,
                        SearchProgress& progress, SearchResult& out, std::string& error) = 0;
};

// One residual per tolerance row of `profile` whose value is valid on both
// sides; a row with an invalid side is skipped (it cannot be judged, and
// the report shows the value as invalid instead).
inline std::vector<FeatureResidual> feature_residuals(const InstrumentProfile& profile, const FeatureSet& reference,
                                                      const FeatureSet& ours) {
    std::vector<FeatureResidual> out;
    for (const auto& t : profile.tolerances) {
        const FeatureValue* r = reference.find(t.family, t.value);
        const FeatureValue* o = ours.find(t.family, t.value);
        if (!r || !o || !r->valid || !o->valid) continue;
        FeatureResidual fr;
        fr.family = t.family;
        fr.value = t.value;
        fr.distance = feature_distance(t.metric, r->values, o->values);
        fr.tolerance = t.tolerance;
        fr.verdict = verdict_for(fr.distance, t.tolerance);
        out.push_back(std::move(fr));
    }
    return out;
}

// The search cost: sum of family weight * distance / tolerance. A family
// with no weight row counts 1. Non-finite distances make the cost infinite.
inline double search_cost(const InstrumentProfile& profile, const std::vector<FeatureResidual>& residuals) {
    double cost = 0.0;
    for (const auto& r : residuals) {
        double w = 1.0;
        for (const auto& fw : profile.weights)
            if (fw.family == r.family) w = fw.weight;
        if (!std::isfinite(r.distance)) return HUGE_VAL;
        cost += w * r.distance / r.tolerance;
    }
    return cost;
}

}  // namespace sonora::analyze
