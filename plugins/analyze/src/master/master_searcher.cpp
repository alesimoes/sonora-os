// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_searcher.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <limits>
#include <thread>
#include <vector>

#include "cma_es.h"
#include "master_space.h"

namespace sonora::analyze::master {
namespace {

struct Candidate {
    ChainProposal chain;
    MasterDiagnosis projected;  // the excerpt's result moved to whole-song terms
    MasterCost cost;
    double cost_value = HUGE_VAL;
    bool valid = false;
};

// Everything one search needs about the untreated mix, measured once.
struct Baseline {
    MasterDiagnosis excerpt;  // of the loud excerpt, untreated
    MasterDiagnosis whole;    // of the whole mix (the request's input)
};

MasterDiagnosis project(const MasterDiagnosis& ex_after, const Baseline& base) {
    MasterDiagnosis p = ex_after;
    p.integrated_lufs = ex_after.integrated_lufs + (base.whole.integrated_lufs - base.excerpt.integrated_lufs);
    for (int b = 0; b < kThirdOctaveBands; ++b)
        if (ex_after.band_valid[b] && base.whole.band_valid[b] && base.excerpt.band_valid[b])
            p.deviation_db[b] = ex_after.deviation_db[b] + (base.whole.deviation_db[b] - base.excerpt.deviation_db[b]);
    return p;
}

bool all_within(const std::vector<FeatureResidual>& r, double share) {
    for (const auto& x : r)
        if (!(x.distance <= share * x.tolerance)) return false;
    return true;
}

class Run {
public:
    Run(const MasterSearchRequest& req, SearchProgress& progress) : req_(req), progress_(progress) {}

    bool prepare(MasterMeasurer& measurer, std::string& error) {
        base_.whole = req_.input;
        return measurer.measure(req_.excerpt, req_.curve, base_.excerpt, error);
    }

    // Renders, measures and costs one chain with the given renderer and
    // measurer; touches nothing else, so workers may call it at once.
    bool compute(const ChainProposal& chain, double pull, MasterRenderer& renderer, MasterMeasurer& measurer,
                 Candidate& c, std::string& error) const {
        StereoBuffer out;
        MasterDiagnosis ex;
        c = Candidate{};
        c.chain = chain;
        c.chain.residuals.clear();
        // What is rendered is what would be applied: the steps that change nothing are not.
        const ChainProposal rendered = prune_neutral(chain);
        if (!renderer.render(rendered, req_.excerpt, out, c.cost.gr_peak_db, c.cost.gr_average_db, error) ||
            !measurer.measure(out, req_.curve, ex, error))
            return false;
        c.projected = project(ex, base_);
        if (!req_.quiet.left.empty()) {
            StereoBuffer quiet_out;
            double qpeak = 0.0, qavg = 0.0;
            if (!renderer.render(rendered, req_.quiet, quiet_out, qpeak, qavg, error)) return false;
            c.projected.quiet_gr_db = qpeak;
        }
        c.cost.crest_before_db = base_.excerpt.crest_db;
        c.cost.crest_after_db = ex.crest_db;
        c.cost.lra_before_lu = base_.excerpt.loudness_range_lu;
        c.cost.lra_after_lu = ex.loudness_range_lu;
        c.cost.turn_down_db = turn_down_at(req_.target.lufs, c.cost.destination_lufs);
        c.chain.residuals = master_residuals(req_.target, req_.tolerances, base_.excerpt, c.projected, c.cost);
        const double base_cost = master_search_cost(c.chain.residuals, req_.tolerances, c.cost);
        c.cost_value = std::isfinite(base_cost) ? base_cost + pull : base_cost;
        c.valid = true;
        return true;
    }

    // Counts the evaluation and keeps the best; in candidate order, on the calling thread.
    void fold(const Candidate& c) {
        ++evals;
        if (!best.valid || c.cost_value < best.cost_value) best = c;
        progress_.on_evaluation(evals, req_.budget, best.cost_value, best.chain.residuals);
    }

    bool converged() const {
        return best.valid && std::isfinite(best.cost_value) && all_within(best.chain.residuals, kConvergedShare);
    }

    const Baseline& baseline() const { return base_; }
    int evals = 0;
    Candidate best;

private:
    const MasterSearchRequest& req_;
    SearchProgress& progress_;
    Baseline base_;
};

// The seed with every move taken out but the level: nothing for the limiter
// to do unless the mix already exceeds the ceiling, so no crest is paid.
ChainProposal neutral_chain(const ChainProposal& seed, const LoudnessTarget& t, const MasterDiagnosis& excerpt_in,
                            double move_db) {
    ChainProposal c = seed;
    c.residuals.clear();
    for (ProposalStep& s : c.steps) {
        for (ProposalParam& p : s.params) {
            if (s.plugin_id == "eq" && p.id.find("_gain") != std::string::npos) p.value = 0.0;
            if (s.plugin_id == "multiband" && p.id.find("_ratio") != std::string::npos) p.value = 1.0;
            if (s.plugin_id == "imager" && p.id.rfind("width_", 0) == 0) p.value = 100.0;
            if (s.plugin_id == "mastering") {
                if (p.id.find("_gain") != std::string::npos && p.id != "gain") p.value = 0.0;
                if (p.id == "comp_threshold") p.value = 0.0;
                if (p.id == "sat_mix") p.value = 0.0;
            }
        }
    }
    // Quieter than the mix needs to be, never louder than the ceiling allows.
    const double headroom = t.ceiling_dbtp - excerpt_in.true_peak_dbtp - 0.1;
    const double want = std::min(move_db, headroom);
    ProposalStep* con = find_step(c, "mastering");
    ProposalStep* eq = find_step(c, "eq");
    const ProposalParam* gain = con ? find_param(*con, "gain") : nullptr;
    const ProposalParam* out = eq ? find_param(*eq, "output") : nullptr;
    const double have = (gain ? gain->value : 0.0) + (out ? out->value : 0.0);
    return with_gain_delta(c, want - have);
}

// A worker's own renderer and measurer (a processor holds state).
struct Worker {
    std::unique_ptr<MasterRenderer> renderer;
    std::unique_ptr<MasterMeasurer> measurer;
};

// Renders the candidates of one generation, in parallel when there are workers.
// results[k] holds candidate k; ok[k] false means errors[k] says why.
void compute_generation(const Run& run, const std::vector<ChainProposal>& chains, const std::vector<double>& pulls,
                        MasterRenderer& main_renderer, MasterMeasurer& main_measurer, std::vector<Worker>& workers,
                        std::vector<Candidate>& results, std::vector<char>& ok, std::vector<std::string>& errors) {
    const std::size_t n = chains.size();
    results.assign(n, Candidate{});
    ok.assign(n, 0);
    errors.assign(n, std::string());
    std::atomic<std::size_t> next{0};
    auto work = [&](MasterRenderer& r, MasterMeasurer& m) {
        for (;;) {
            const std::size_t k = next.fetch_add(1);
            if (k >= n) return;
            try {
                ok[k] = run.compute(chains[k], pulls[k], r, m, results[k], errors[k]) ? 1 : 0;
            } catch (const std::exception& e) {
                errors[k] = std::string("master search: ") + e.what();
            }
        }
    };
    std::vector<std::thread> threads;
    const std::size_t use = std::min(workers.size(), n > 0 ? n - 1 : 0);
    for (std::size_t w = 0; w < use; ++w)
        threads.emplace_back([&work, &workers, w] { work(*workers[w].renderer, *workers[w].measurer); });
    work(main_renderer, main_measurer);
    for (auto& t : threads) t.join();
}

}  // namespace

bool CmaMasterSearcher::search(const MasterSearchRequest& request, MasterRenderer& renderer, MasterMeasurer& measurer,
                               SearchProgress& progress, MasterSearchResult& out, std::string& error) {
    MasterSearchResult result;
    if (progress.cancelled()) {
        result.cancelled = true;
        out = std::move(result);
        return true;
    }
    if (request.excerpt.left.empty() || request.excerpt.left.size() != request.excerpt.right.size()) {
        error = "master search: empty excerpt";
        return false;
    }
    const int budget = std::max(request.budget, 1);
    MasterSearchRequest req = request;
    req.budget = budget;
    Run run(req, progress);
    if (!run.prepare(measurer, error)) return false;

    auto one = [&](const ChainProposal& chain, double pull, Candidate& c) {
        if (!run.compute(chain, pull, renderer, measurer, c, error)) return false;
        run.fold(c);
        return true;
    };

    // 1. The seed, its level calibrated: loudness is near-linear in gain
    //    until the limiter bites, so a few corrections land it.
    ChainProposal base = request.seed;
    Candidate c;
    bool cancelled = false;
    for (int i = 0; i <= kCalibrationSteps && run.evals < budget; ++i) {
        if (progress.cancelled()) {
            cancelled = true;
            break;
        }
        if (!one(base, 0.0, c)) return false;
        const double err = c.projected.integrated_lufs - request.target.lufs;
        if (std::fabs(err) < 0.1 || i == kCalibrationSteps) break;
        base = with_gain_delta(base, std::max(-6.0, std::min(6.0, -err)));
    }
    const ChainProposal calibrated = base;

    // 2. The level-only chain: the candidate that always respects the crest limit.
    const double move = request.target.lufs - run.baseline().whole.integrated_lufs;
    if (!cancelled && progress.cancelled()) cancelled = true;
    if (!cancelled && run.evals < budget &&
        !one(neutral_chain(request.seed, request.target, run.baseline().excerpt, move), 0.0, c))
        return false;

    // 3. CMA-ES around the calibrated seed.
    const std::vector<MasterDim> dims = master_dims(calibrated);
    const std::vector<double> start = encode_point(dims, calibrated);
    std::vector<Worker> workers;
    if (workers_ > 1 && renderers_ && measurers_) {
        const int extra = std::min(workers_, kMaxWorkers) - 1;
        for (int w = 0; w < extra; ++w) workers.push_back({renderers_(), measurers_()});
    }
    if (!cancelled && !dims.empty() && !run.converged()) {
        tonematch::CmaEs es(start, kInitialSigma, kSearchPopulation, request.rng_seed);
        while (run.evals < budget && !run.converged() && !cancelled) {
            const auto pop = es.ask();
            const std::size_t n = std::min<std::size_t>(pop.size(), static_cast<std::size_t>(budget - run.evals));
            std::vector<ChainProposal> chains;
            std::vector<double> pulls;
            for (std::size_t k = 0; k < n; ++k) {
                double pull = 0.0;
                for (std::size_t i = 0; i < pop[k].size(); ++i) pull += std::fabs(pop[k][i] - start[i]);
                pulls.push_back(kSeedPull * pull / double(pop[k].size()));
                chains.push_back(decode_point(dims, calibrated, pop[k]));
            }
            std::vector<Candidate> results;
            std::vector<char> ok;
            std::vector<std::string> errors;
            compute_generation(run, chains, pulls, renderer, measurer, workers, results, ok, errors);
            std::vector<double> costs(pop.size(), std::numeric_limits<double>::infinity());
            bool whole = n == pop.size();
            for (std::size_t k = 0; k < n; ++k) {
                if (!ok[k]) {
                    error = errors[k].empty() ? "master search: a candidate failed" : errors[k];
                    return false;
                }
                if (run.converged()) {
                    whole = false;
                    break;
                }
                if (progress.cancelled()) {
                    whole = false;
                    cancelled = true;
                    break;
                }
                run.fold(results[k]);
                costs[k] = results[k].cost_value;
            }
            if (!whole) break;
            es.tell(costs);
            if (es.step_extent() < 1e-4) break;
        }
    }

    result.proposal = run.best.chain;
    result.after = run.best.projected;
    result.cost = run.best.cost;
    result.search_cost = run.best.cost_value;
    result.evaluations = run.evals;
    result.cancelled = cancelled;
    result.stopped_at_budget = !run.converged() && !cancelled && run.evals >= budget;
    out = std::move(result);
    return true;
}

}  // namespace sonora::analyze::master
