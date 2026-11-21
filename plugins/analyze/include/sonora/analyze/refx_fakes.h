// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the reference FX seams (ADR-0339 §3), so the command, the
// planner and the UI run without real descriptors, model or processors.
// Separation uses FakeSeparationBackend (separation_fakes.h).
// - FakeWidthDescriptor: L/R correlation of the stem, method Dsp.
// - FakeRefxEstimator: available or not; one Net modulation guess.
// - FakeRefxRenderer: gain-only, the step's "output" parameter in dB.
// - FakeRefxSearcher: renders once, returns the warm start graded
//   Approximate with method Search, one `widener` step per stem, and an
//   `unreached` line for every Net effect (no chorus in the fake chain).
// Deterministic. Offline only; allocates.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze {

class FakeWidthDescriptor final : public RefxDescriptor {
public:
    RefxKind kind() const override { return RefxKind::Width; }
    bool describe(const RefxStemAudio& stem, double, RefxEffect& out, std::string& error) override {
        ++calls;
        if (stem.audio.left.size() != stem.audio.right.size()) {
            error = "fake width: channels differ in length";
            return false;
        }
        double lr = 0.0, ll = 0.0, rr = 0.0;
        for (std::size_t i = 0; i < stem.audio.left.size(); ++i) {
            lr += double(stem.audio.left[i]) * stem.audio.right[i];
            ll += double(stem.audio.left[i]) * stem.audio.left[i];
            rr += double(stem.audio.right[i]) * stem.audio.right[i];
        }
        out = RefxEffect{};
        out.kind = RefxKind::Width;
        out.method = RefxMethod::Dsp;
        if (ll <= 0.0 || rr <= 0.0) {
            out.grade = RefxGrade::NotReached;
            out.reason = "silent stem";
            return true;
        }
        out.params.push_back({"correlation", lr / std::sqrt(ll * rr)});
        out.grade = RefxGrade::Approximate;
        out.reason = "measured, not yet searched";
        return true;
    }
    int calls = 0;
};

class FakeRefxEstimator final : public RefxEstimator {
public:
    explicit FakeRefxEstimator(bool available) : available_(available) {}
    bool available() const override { return available_; }
    bool estimate(const RefxStemAudio&, std::vector<RefxEffect>& out, std::string&) override {
        ++calls;
        RefxEffect e;
        e.kind = RefxKind::Modulation;
        e.method = RefxMethod::Net;
        e.grade = RefxGrade::Approximate;
        e.reason = "inverse estimate";
        e.params.push_back({"rate_hz", 0.5});
        out.push_back(std::move(e));
        return true;
    }
    int calls = 0;

private:
    bool available_;
};

class FakeRefxRenderer final : public RefxChainRenderer {
public:
    bool render(const std::vector<RefxChainStep>& steps, const RefxStereo& dry, RefxStereo& out,
                std::string& error) override {
        ++renders;
        if (dry.left.size() != dry.right.size()) {
            error = "fake renderer: channels differ in length";
            return false;
        }
        double db = 0.0;
        for (const auto& s : steps)
            for (const auto& p : s.params)
                if (p.id == "output") db += p.value;
        const float g = static_cast<float>(std::pow(10.0, db / 20.0));
        out.sample_rate = dry.sample_rate;
        out.left = dry.left;
        out.right = dry.right;
        for (auto& v : out.left) v *= g;
        for (auto& v : out.right) v *= g;
        return true;
    }
    int renders = 0;
};

class FakeRefxSearcher final : public RefxSearcher {
public:
    bool search(const RefxSearchRequest& req, RefxChainRenderer& renderer, const std::vector<RefxDescriptor*>&,
                const RunOptions& run, RefxSearchResult& out, std::string& error) override {
        ++calls;
        last_seed = req.seed;
        last_dry_frames = req.dry.left.size();
        if (run.cancel && run.cancel->load()) {
            error = "cancelled";
            return false;
        }
        out = RefxSearchResult{};
        RefxChainStep step{req.target.role, "widener", {{"output", 0.0}}};
        for (const auto& e : req.warm_start)
            if (e.kind == RefxKind::Width)
                for (const auto& p : e.params) step.params.push_back({"width", 1.0 - p.value});
        RefxStereo rendered;
        if (!renderer.render({step}, req.dry.left.empty() ? req.target.audio : req.dry, rendered, error))
            return false;
        for (RefxEffect e : req.warm_start) {
            if (e.method == RefxMethod::Net) {
                out.unreached.push_back(std::string("not reachable with the native chain: missing ") +
                                        refx_kind_name(e.kind));
                e.grade = RefxGrade::NotReached;
                e.reason = "no chorus in the fake chain";
            } else if (e.grade != RefxGrade::NotReached) {
                e.method = RefxMethod::Search;
                e.reason = "fake search";
            }
            out.effects.push_back(std::move(e));
        }
        out.chain.push_back(std::move(step));
        out.distance = 0.25;
        out.iterations = 1;
        out.time_s = 0.0;
        return true;
    }
    int calls = 0;
    long long last_seed = 0;
    std::size_t last_dry_frames = 0;
};

}  // namespace sonora::analyze
