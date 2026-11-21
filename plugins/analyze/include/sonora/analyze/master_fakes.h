// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the Master Assistant seams (ADR-0318 §5), so the command, the
// window's view model and the search's tests run without the processors:
// - FakeMasterRenderer: applies the mastering step's "gain" (dB), then a
//   hard clip at the step's "ceiling" (dBFS); GR is the clipped amount.
// - FakeMasterMeasurer: sample peak as true peak, RMS as loudness (a
//   stand-in, not BS.1770), crest and correlation; bands stay invalid.
// - FakeMasterSearcher: evaluates the seed once and returns it with honest
//   residuals; honours cancel.
// Offline only; allocates.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "sonora/analyze/master_search.h"

namespace sonora::analyze {

class FakeMasterRenderer final : public MasterRenderer {
public:
    bool render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out, double& gr_peak_db,
                double& gr_average_db, std::string& error) override {
        ++renders;
        if (in.left.empty() || in.left.size() != in.right.size()) {
            error = "fake master renderer: empty or unequal channels";
            return false;
        }
        double gain_db = 0.0, ceiling_db = 0.0;
        for (const auto& s : chain.steps)
            if (s.plugin_id == "mastering")
                for (const auto& p : s.params) {
                    if (p.id == "gain") gain_db = p.value;
                    if (p.id == "ceiling") ceiling_db = p.value;
                }
        const double g = std::pow(10.0, gain_db / 20.0);
        const double c = std::pow(10.0, ceiling_db / 20.0);
        out.sample_rate = in.sample_rate;
        out.left.resize(in.left.size());
        out.right.resize(in.right.size());
        double worst = 0.0, sum = 0.0;
        auto one = [&](float x) {
            const double y = g * double(x);
            const double clipped = std::clamp(y, -c, c);
            const double gr = std::fabs(y) > c ? 20.0 * std::log10(std::fabs(y) / c) : 0.0;
            worst = std::max(worst, gr);
            sum += gr;
            return static_cast<float>(clipped);
        };
        for (std::size_t i = 0; i < in.left.size(); ++i) {
            out.left[i] = one(in.left[i]);
            out.right[i] = one(in.right[i]);
        }
        gr_peak_db = worst;
        gr_average_db = sum / double(2 * in.left.size());
        return true;
    }

    int renders = 0;
};

class FakeMasterMeasurer final : public MasterMeasurer {
public:
    bool measure(const StereoBuffer& audio, const SpectralTarget&, MasterDiagnosis& out, std::string& error) override {
        if (audio.left.empty() || audio.left.size() != audio.right.size()) {
            error = "fake master measurer: empty or unequal channels";
            return false;
        }
        double peak = 0.0, sq = 0.0, lr = 0.0, ll = 0.0, rr = 0.0;
        for (std::size_t i = 0; i < audio.left.size(); ++i) {
            const double l = audio.left[i], r = audio.right[i];
            peak = std::max({peak, std::fabs(l), std::fabs(r)});
            sq += l * l + r * r;
            lr += l * r;
            ll += l * l;
            rr += r * r;
        }
        const double rms = std::sqrt(sq / double(2 * audio.left.size()));
        MasterDiagnosis d;
        d.true_peak_dbtp = peak > 0.0 ? 20.0 * std::log10(peak) : -200.0;
        d.integrated_lufs = rms > 0.0 ? 20.0 * std::log10(rms) : -200.0;
        d.max_short_term_lufs = d.integrated_lufs;
        d.crest_db = rms > 0.0 ? d.true_peak_dbtp - d.integrated_lufs : 0.0;
        d.plr_db = d.crest_db;
        d.correlation = ll > 0.0 && rr > 0.0 ? lr / std::sqrt(ll * rr) : 1.0;
        out = d;
        return true;
    }
};

class FakeMasterSearcher final : public MasterSearcher {
public:
    bool search(const MasterSearchRequest& request, MasterRenderer& renderer, MasterMeasurer& measurer,
                SearchProgress& progress, MasterSearchResult& out, std::string& error) override {
        MasterSearchResult r;
        if (progress.cancelled()) {
            r.cancelled = true;
            out = std::move(r);
            return true;
        }
        StereoBuffer rendered;
        if (!renderer.render(request.seed, request.excerpt, rendered, r.cost.gr_peak_db, r.cost.gr_average_db,
                             error) ||
            !measurer.measure(rendered, request.curve, r.after, error))
            return false;
        r.cost.crest_before_db = request.input.crest_db;
        r.cost.crest_after_db = r.after.crest_db;
        r.cost.lra_before_lu = request.input.loudness_range_lu;
        r.cost.lra_after_lu = r.after.loudness_range_lu;
        r.cost.turn_down_db = turn_down_at(request.target.lufs, r.cost.destination_lufs);
        r.proposal = request.seed;
        r.proposal.residuals =
            master_residuals(request.target, request.tolerances, request.input, r.after, r.cost);
        r.search_cost = master_search_cost(r.proposal.residuals, request.tolerances, r.cost);
        r.evaluations = 1;
        r.stopped_at_budget = request.budget <= 1;
        progress.on_evaluation(1, request.budget, r.search_cost, r.proposal.residuals);
        out = std::move(r);
        return true;
    }
};

}  // namespace sonora::analyze
