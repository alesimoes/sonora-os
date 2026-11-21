// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the predictor seam (ADR-0310 §3), against the tonematch fakes
// (tone_search_fakes.h), whose renderer's only search parameter is the
// saturator's drive:
// - FakeParamPredictor: the true drive plus a fixed offset, as a
//   saturator-only chain, with a fixed step scale.
// - FailingParamPredictor: always fails, to prove the fallback.
// - FakeDescentSearcher: a deterministic 1-D descent on the drive that
//   starts from the warm start when set (else the seed) and stops at green
//   or at the budget, so a test can count evaluations saved.
// Offline only; allocates.
#pragma once

#include <string>
#include <utility>

#include "sonora/analyze/param_predictor.h"
#include "sonora/analyze/tone_search_fakes.h"

namespace sonora::analyze {

class FakeParamPredictor final : public ParamPredictor {
public:
    FakeParamPredictor(double true_drive_db, double offset_db) : drive_db_(true_drive_db + offset_db) {}

    bool predict(const PredictorInput& input, WarmStart& out, std::string&) override {
        ++calls;
        last_head = input.head;
        out.seed = saturator_only_seed(drive_db_);
        out.step_scale.clear();
        out.model_id = "fake-predictor/1";
        return true;
    }

    int calls = 0;
    PredictorHead last_head = PredictorHead::Guitar;

private:
    double drive_db_;
};

class FailingParamPredictor final : public ParamPredictor {
public:
    bool predict(const PredictorInput&, WarmStart&, std::string& error) override {
        ++calls;
        error = "missing model";
        return false;
    }
    int calls = 0;
};

class FakeDescentSearcher final : public ToneSearcher {
public:
    // Initial step in dB when the warm start carries no step scale.
    explicit FakeDescentSearcher(double step_db = 4.0) : default_step_db_(step_db) {}

    bool search(const SearchRequest& request, ChainRenderer& renderer, FeatureExtractor& extractor,
                SearchProgress& progress, SearchResult& out, std::string& error) override {
        const ChainProposal& start = request.warm_start ? request.warm_start->seed : request.seed;
        double step = default_step_db_;
        if (request.warm_start && !request.warm_start->step_scale.empty())
            step = request.warm_start->step_scale[0] * drive_range_db(request.profile);
        SearchResult best;
        best.cost = HUGE_VAL;
        double x = drive_of(start);
        if (!evaluate(request, renderer, extractor, progress, x, best, error)) return false;
        double at = x;
        while (!done(best, request.budget) && !progress.cancelled() && step > 0.05) {
            bool moved = false;
            for (double d : {step, -step}) {
                if (done(best, request.budget) || progress.cancelled()) break;
                const double before = best.cost;
                if (!evaluate(request, renderer, extractor, progress, at + d, best, error)) return false;
                if (best.cost < before) {
                    at += d;
                    moved = true;
                    break;
                }
            }
            if (!moved) step *= 0.5;
        }
        best.cancelled = progress.cancelled();
        best.stopped_at_budget = best.evaluations >= request.budget && !all_green(best);
        out = std::move(best);
        return true;
    }

private:
    static double drive_of(const ChainProposal& c) {
        for (const auto& s : c.steps)
            if (s.plugin_id == "saturator")
                for (const auto& p : s.params)
                    if (p.id == "drive") return p.value;
        return 0.0;
    }
    static double drive_range_db(const InstrumentProfile& profile) {
        for (const auto& p : profile.params)
            if (p.plugin_id == "saturator" && p.param_id == "drive") return p.max - p.min;
        return 36.0;
    }
    static bool all_green(const SearchResult& r) {
        if (r.proposal.residuals.empty()) return false;
        for (const auto& f : r.proposal.residuals)
            if (f.verdict != Verdict::Green) return false;
        return true;
    }
    static bool done(const SearchResult& r, int budget) { return all_green(r) || r.evaluations >= budget; }

    bool evaluate(const SearchRequest& request, ChainRenderer& renderer, FeatureExtractor& extractor,
                  SearchProgress& progress, double drive_db, SearchResult& best, std::string& error) {
        const ChainProposal chain = saturator_only_seed(drive_db);
        MonoBuffer rendered;
        FeatureSet features;
        if (!renderer.render(chain, request.di, rendered, error) ||
            !extractor.extract(rendered, request.profile, features, error))
            return false;
        auto residuals = feature_residuals(request.profile, request.reference, features);
        const double cost = search_cost(request.profile, residuals);
        ++best.evaluations;
        if (cost < best.cost) {
            best.cost = cost;
            best.proposal = chain;
            best.proposal.residuals = std::move(residuals);
            best.features = std::move(features);
        }
        progress.on_evaluation(best.evaluations, request.budget, best.cost, best.proposal.residuals);
        return true;
    }

    double default_step_db_;
};

}  // namespace sonora::analyze
