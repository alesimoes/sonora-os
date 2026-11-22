// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_searcher.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "cma_es.h"

namespace sonora::analyze::tonematch {
namespace {

double family_weight(const InstrumentProfile& p, const std::string& family) {
    for (const auto& w : p.weights)
        if (w.family == family) return w.weight;
    return 1.0;
}

double normalise_value(const SearchParam& p, double v) {
    const double u = p.log ? std::log(v / p.min) / std::log(p.max / p.min) : (v - p.min) / (p.max - p.min);
    return std::min(1.0, std::max(0.0, u));
}

bool measurable(const FeatureSet& s, const FeatureTolerance& t) {
    const FeatureValue* v = s.find(t.family, t.value);
    return v && v->valid;
}

// Every row measurable on the reference is measurable on `ours` and within
// `share` of its tolerance.
bool within_share(const InstrumentProfile& profile, const FeatureSet& reference, const FeatureSet& ours,
                  const std::vector<FeatureResidual>& residuals, double share) {
    std::size_t judged = 0;
    for (const auto& t : profile.tolerances) {
        if (!measurable(reference, t)) continue;
        if (!measurable(ours, t)) return false;
        ++judged;
    }
    if (judged == 0) return false;
    for (const auto& r : residuals)
        if (!(r.distance <= share * r.tolerance)) return false;
    return true;
}

// One initial step per search axis from the predictor's per-parameter scale
// (profile row order). Empty when there is no scale, so the default sigma
// applies; an axis whose row is not found keeps the default.
std::vector<double> axis_sigmas(const InstrumentProfile& profile, const std::vector<SearchDim>& dims,
                                const std::vector<double>& step_scale) {
    if (step_scale.size() != profile.params.size()) return {};
    std::vector<double> out;
    for (const auto& d : dims) {
        double s = kInitialSigma;
        for (std::size_t i = 0; i < profile.params.size(); ++i)
            if (profile.params[i].plugin_id == d.range.plugin_id && profile.params[i].param_id == d.range.param_id)
                s = step_scale[i];
        out.push_back(s);
    }
    return out;
}

}  // namespace

std::vector<SearchDim> search_dims(const InstrumentProfile& profile, const ChainProposal& seed) {
    std::vector<SearchDim> dims;
    for (std::size_t s = 0; s < seed.steps.size(); ++s) {
        if (seed.steps[s].target != StepTarget::Track) continue;
        for (std::size_t q = 0; q < seed.steps[s].params.size(); ++q)
            for (const auto& sp : profile.params)
                if (sp.plugin_id == seed.steps[s].plugin_id && sp.param_id == seed.steps[s].params[q].id)
                    dims.push_back({s, q, sp});
    }
    return dims;
}

std::vector<double> encode_point(const std::vector<SearchDim>& dims, const ChainProposal& chain) {
    std::vector<double> u;
    for (const auto& d : dims) u.push_back(normalise_value(d.range, chain.steps[d.step].params[d.param].value));
    return u;
}

ChainProposal decode_point(const std::vector<SearchDim>& dims, const ChainProposal& seed, const std::vector<double>& u) {
    ChainProposal c = seed;
    c.residuals.clear();
    for (std::size_t i = 0; i < dims.size(); ++i)
        c.steps[dims[i].step].params[dims[i].param].value = denormalise(dims[i].range, u[i]);
    return c;
}

double candidate_cost(const InstrumentProfile& profile, const FeatureSet& reference, const FeatureSet& ours) {
    double cost = search_cost(profile, feature_residuals(profile, reference, ours));
    for (const auto& t : profile.tolerances)
        if (measurable(reference, t) && !measurable(ours, t)) cost += 10.0 * family_weight(profile, t.family);
    return cost;
}

bool CmaToneSearcher::search(const SearchRequest& request, ChainRenderer& renderer, FeatureExtractor& extractor,
                             SearchProgress& progress, SearchResult& out, std::string& error) {
    const InstrumentProfile& profile = request.profile;
    const int budget = std::max(request.budget, 1);
    // ADR-0310: a warm start replaces the static seed; unset is the search
    // exactly as it was.
    const ChainProposal& seed = request.warm_start ? request.warm_start->seed : request.seed;
    const auto dims = search_dims(profile, seed);

    SearchResult best;
    best.proposal = seed;
    best.cost = std::numeric_limits<double>::infinity();
    int evals = 0;
    bool converged = false, cancelled = false;

    auto evaluate = [&](const std::vector<double>& u, double& cost) -> bool {
        ChainProposal c = decode_point(dims, seed, u);
        MonoBuffer rendered;
        FeatureSet f;
        if (!renderer.render(c, request.di, rendered, error) || !extractor.extract(rendered, profile, f, error))
            return false;
        c.residuals = feature_residuals(profile, request.reference, f);
        cost = candidate_cost(profile, request.reference, f);
        ++evals;
        if (cost < best.cost) {
            best.cost = cost;
            best.proposal = c;
            best.features = f;
            converged = within_share(profile, request.reference, f, c.residuals, kConvergedShare);
        }
        progress.on_evaluation(evals, budget, best.cost, best.proposal.residuals);
        return true;
    };

    if (progress.cancelled()) {
        best.cancelled = true;
        best.cost = 0.0;
        out = std::move(best);
        return true;
    }
    const std::vector<double> start = encode_point(dims, seed);
    double c0 = 0.0;
    if (!evaluate(start, c0)) return false;

    if (!dims.empty()) {
        const std::vector<double> sigmas = request.warm_start ? axis_sigmas(profile, dims, request.warm_start->step_scale)
                                                              : std::vector<double>();
        CmaEs es = sigmas.empty() ? CmaEs(start, kInitialSigma, kSearchPopulation, request.rng_seed)
                                  : CmaEs(start, sigmas, kSearchPopulation, request.rng_seed);
        while (evals < budget && !converged && !cancelled) {
            const auto pop = es.ask();
            std::vector<double> costs(pop.size(), std::numeric_limits<double>::infinity());
            bool whole = true;
            for (std::size_t k = 0; k < pop.size(); ++k) {
                if (evals >= budget || converged) {
                    whole = false;
                    break;
                }
                if (progress.cancelled()) {
                    whole = false;
                    cancelled = true;
                    break;
                }
                if (!evaluate(pop[k], costs[k])) return false;
            }
            if (!whole) break;
            es.tell(costs);
            if (es.step_extent() < 1e-4) break;
        }
    }
    best.evaluations = evals;
    best.cancelled = cancelled;
    best.stopped_at_budget = !converged && !cancelled && evals >= budget;
    out = std::move(best);
    return true;
}

}  // namespace sonora::analyze::tonematch
