// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the tonematch seams (ADR-0309 §4), so the command, the UI's
// view model and the search's own tests run without the native processors
// or the real feature extractors:
// - FakeChainRenderer: a known one-pole low-pass, then tanh driven by the
//   saturator step's "drive" (dB). Deterministic and cheap.
// - FakeFeatureExtractor: measures only dynamics.crest_db (peak over RMS);
//   every other value of the profile stays invalid.
// - FakeToneSearcher: evaluates the seed chain once (render, measure,
//   residuals), reports it, and returns it; honours cancel.
// Offline only; allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"

namespace sonora::analyze {

class FakeChainRenderer final : public ChainRenderer {
public:
    // Coefficient of y[n] = a*x[n] + (1-a)*y[n-1].
    explicit FakeChainRenderer(double lowpass_a = 0.5) : a_(lowpass_a) {}

    bool render(const ChainProposal& chain, const MonoBuffer& di, MonoBuffer& out, std::string& error) override {
        ++renders;
        if (di.samples.empty()) {
            error = "fake renderer: empty DI";
            return false;
        }
        double drive_db = 0.0;
        for (const auto& s : chain.steps)
            if (s.target == StepTarget::Track && s.plugin_id == "saturator")
                for (const auto& p : s.params)
                    if (p.id == "drive") drive_db = p.value;
        const double g = std::pow(10.0, drive_db / 20.0);
        out.sample_rate = di.sample_rate;
        out.samples.resize(di.samples.size());
        double y = 0.0;
        for (std::size_t i = 0; i < di.samples.size(); ++i) {
            y = a_ * double(di.samples[i]) + (1.0 - a_) * y;
            out.samples[i] = static_cast<float>(std::tanh(g * y));
        }
        return true;
    }

    int renders = 0;

private:
    double a_;
};

class FakeFeatureExtractor final : public FeatureExtractor {
public:
    bool extract(const MonoBuffer& audio, const InstrumentProfile& profile, FeatureSet& out,
                 std::string& error) override {
        if (audio.samples.empty()) {
            error = "fake extractor: empty audio";
            return false;
        }
        out = make_feature_set(profile.families);
        double peak = 0.0, sum = 0.0;
        for (float x : audio.samples) {
            peak = std::max(peak, std::fabs(double(x)));
            sum += double(x) * double(x);
        }
        const double rms = std::sqrt(sum / double(audio.samples.size()));
        for (auto& f : out.families)
            for (auto& v : f.values)
                if (f.family == "dynamics" && v.id == "crest_db" && rms > 0.0) {
                    v.values[0] = 20.0 * std::log10(peak / rms);
                    v.valid = true;
                }
        return true;
    }
};

class FakeToneSearcher final : public ToneSearcher {
public:
    bool search(const SearchRequest& request, ChainRenderer& renderer, FeatureExtractor& extractor,
                SearchProgress& progress, SearchResult& out, std::string& error) override {
        SearchResult r;
        r.proposal = request.seed;
        if (progress.cancelled()) {
            r.cancelled = true;
            out = std::move(r);
            return true;
        }
        MonoBuffer rendered;
        if (!renderer.render(request.seed, request.di, rendered, error) ||
            !extractor.extract(rendered, request.profile, r.features, error))
            return false;
        r.proposal.residuals = feature_residuals(request.profile, request.reference, r.features);
        r.cost = search_cost(request.profile, r.proposal.residuals);
        r.evaluations = 1;
        r.stopped_at_budget = request.budget <= 1;
        progress.on_evaluation(1, request.budget, r.cost, r.proposal.residuals);
        out = std::move(r);
        return true;
    }
};

// A progress sink that records what it saw; `cancel_after` > 0 cancels once
// that many evaluations were reported.
class RecordingProgress final : public SearchProgress {
public:
    void on_evaluation(int evaluation, int, double best_cost, const std::vector<FeatureResidual>&) override {
        last_evaluation = evaluation;
        last_cost = best_cost;
        ++calls;
    }
    bool cancelled() const override { return cancel_now || (cancel_after > 0 && calls >= cancel_after); }

    int calls = 0;
    int last_evaluation = 0;
    double last_cost = 0.0;
    int cancel_after = 0;
    bool cancel_now = false;
};

// The chain to start from when no capture is installed (ADR-0309 §3):
// pre-EQ, saturator, cabinet (AS Amp, head off), post-EQ, all at their defaults but drive.
inline ChainProposal saturator_only_seed(double drive_db = 12.0) {
    ChainProposal p;
    p.steps.push_back({StepTarget::Track, "", "eq", {}, "", "", {}});
    p.steps.push_back({StepTarget::Track, "", "saturator", {{"drive", drive_db}}, "", "", {}});
    p.steps.push_back({StepTarget::Track, "", "amp", {{"head_on", 0.0}}, "", "", {}});
    p.steps.push_back({StepTarget::Track, "", "eq", {}, "", "", {}});
    return p;
}

}  // namespace sonora::analyze
