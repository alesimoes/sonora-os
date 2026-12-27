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
        c.chain = req_.keep_low_end ? without_low_cut(chain) : chain;
        c.chain.residuals.clear();
        // What is rendered is what would be applied: the steps that change nothing are not.
        const ChainProposal rendered = prune_neutral(c.chain);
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
    void fold(const Candidate& c, int source) {
        ++evals;
        if (!best.valid || c.cost_value < best.cost_value) {
            best = c;
            best_source = source;
        }
        progress_.on_evaluation(evals, req_.budget, best.cost_value, best.chain.residuals);
    }

    bool converged() const {
        return best.valid && std::isfinite(best.cost_value) && all_within(best.chain.residuals, kConvergedShare);
    }

    // A generation has ended: true while the search still gets somewhere.
    bool improving() {
        if (!std::isfinite(best.cost_value)) return true;  // nothing allowed found yet: keep looking
        if (!std::isfinite(plateau_cost_) || best.cost_value < plateau_cost_ - kPlateauGain) {
            plateau_cost_ = best.cost_value;
            idle_generations_ = 0;
        } else {
            ++idle_generations_;
        }
        return idle_generations_ < kPlateauGenerations;
    }

    const Baseline& baseline() const { return base_; }
    int evals = 0;
    Candidate best;
    int best_source = 0;  // 0 the analytic seed, 1 the rules seed

private:
    const MasterSearchRequest& req_;
    SearchProgress& progress_;
    Baseline base_;
    double plateau_cost_ = HUGE_VAL;
    int idle_generations_ = 0;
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

// What ranks two chains when the crest limit makes both costs infinite (a
// target no chain can reach): the sum of distance / tolerance without the
// constraint, so the nearer is still the nearer.
double soft_cost(const Candidate& c) {
    double sum = 0.0;
    for (const auto& r : c.chain.residuals) sum += r.distance / r.tolerance;
    return sum;
}

// True when `a` is a better start than `b`: finite cost first, then the cost.
bool better(const Candidate& a, const Candidate& b) {
    const bool fa = std::isfinite(a.cost_value), fb = std::isfinite(b.cost_value);
    if (fa != fb) return fa;
    return fa ? a.cost_value < b.cost_value : soft_cost(a) < soft_cost(b);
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

// The chain with one of its optional moves taken out, for each such move: what
// step 5 of the search renders to find the ones that do nothing.
std::vector<ChainProposal> without_each_move(const ChainProposal& chain, const ChainProposal& seed) {
    std::vector<ChainProposal> out;
    if (find_step(prune_neutral(chain), "multiband")) {
        ChainProposal c = chain;
        for (ProposalParam& p : find_step(c, "multiband")->params)
            if (p.id.find("_ratio") != std::string::npos) p.value = 1.0;
        out.push_back(std::move(c));
    }
    if (find_step(prune_neutral(chain), "imager")) {
        ChainProposal c = chain;
        // The mono bass is asked for by the diagnosis, not by the cost: it goes
        // back to the seed's value, never away.
        const ProposalStep* s = find_step(seed, "imager");
        const ProposalParam* low = s ? find_param(*s, "width_low") : nullptr;
        bool moved = false;
        for (ProposalParam& p : find_step(c, "imager")->params) {
            if (p.id.rfind("width_", 0) != 0) continue;
            const double rest = p.id == "width_low" && low ? low->value : 100.0;
            moved = moved || p.value != rest;
            p.value = rest;
        }
        if (moved) out.push_back(std::move(c));
    }
    if (const ProposalStep* eq = find_step(chain, "eq"))
        for (const ProposalParam& g : eq->params) {
            if (g.id.rfind("bell", 0) != 0 || g.id.find("_gain") == std::string::npos || std::fabs(g.value) <= 0.05) continue;
            const ProposalParam* on = find_param(*eq, (g.id.substr(0, g.id.find('_')) + "_on").c_str());
            if (!on || on->value <= 0.5) continue;
            ChainProposal c = chain;
            find_param(*find_step(c, "eq"), g.id.c_str())->value = 0.0;
            out.push_back(std::move(c));
        }
    return out;
}

// One first guess and the CMA-ES that grows from it.
struct Strategy {
    int source = 0;  // 0 analytic, 1 rules
    ChainProposal calibrated;
    std::vector<MasterDim> dims;
    std::vector<double> start;
    std::unique_ptr<tonematch::CmaEs> es;
    Candidate best;  // the best candidate this strategy has produced, its calibrated seed included
    bool done = false;
};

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

    auto one = [&](const ChainProposal& chain, int source, Candidate& c) {
        if (!run.compute(chain, 0.0, renderer, measurer, c, error)) return false;
        run.fold(c, source);
        return true;
    };

    // 1. A seed with its level calibrated: loudness is near-linear in gain
    //    until the limiter bites, so a few corrections land it.
    bool cancelled = false;
    auto calibrate = [&](const ChainProposal& seed, int source, Strategy& st) {
        ChainProposal base = seed;
        Candidate c;
        for (int i = 0; i <= kCalibrationSteps && run.evals < budget; ++i) {
            if (progress.cancelled()) {
                cancelled = true;
                break;
            }
            if (!one(base, source, c)) return false;
            st.best = c;
            const double err = c.projected.integrated_lufs - request.target.lufs;
            if (std::fabs(err) < 0.1 || i == kCalibrationSteps) break;
            base = with_gain_delta(base, std::max(-6.0, std::min(6.0, -err)));
        }
        st.source = source;
        st.calibrated = base;
        return true;
    };
    std::vector<Strategy> strategies;
    strategies.emplace_back();
    if (!calibrate(request.seed, 0, strategies[0])) return false;

    // 2. The level-only chain: the candidate that always respects the crest limit.
    Candidate c;
    const double move = request.target.lufs - run.baseline().whole.integrated_lufs;
    if (!cancelled && progress.cancelled()) cancelled = true;
    if (!cancelled && run.evals < budget &&
        !one(neutral_chain(request.seed, request.target, run.baseline().excerpt, move), 0, c))
        return false;

    // 3. ADR-0046's rule table as the other first guess. The one of the two
    //    that costs less is tried first; with budget to spare they race.
    if (!cancelled && !request.alt_seed.steps.empty() && run.evals < budget && !run.converged()) {
        strategies.emplace_back();
        if (!calibrate(request.alt_seed, 1, strategies[1])) return false;
        if (!strategies[1].best.valid) strategies.pop_back();
    }
    if (strategies.size() == 2 && better(strategies[1].best, strategies[0].best)) std::swap(strategies[0], strategies[1]);

    // 4. CMA-ES around the calibrated seeds.
    std::vector<Worker> workers;
    if (workers_ > 1 && renderers_ && measurers_) {
        const int extra = std::min(workers_, kMaxWorkers) - 1;
        for (int w = 0; w < extra; ++w) workers.push_back({renderers_(), measurers_()});
    }
    for (Strategy& st : strategies) {
        st.dims = master_dims(st.calibrated);
        st.start = encode_point(st.dims, st.calibrated);
        if (st.dims.empty())
            st.done = true;
        else
            st.es.reset(new tonematch::CmaEs(st.start, kInitialSigma, kSearchPopulation, request.rng_seed));
    }
    auto live = [&] { return !cancelled && run.evals < budget && !run.converged(); };
    // One generation of `st`; false on a failure (`error` says why).
    auto advance = [&](Strategy& st) {
        const auto pop = st.es->ask();
        const std::size_t n = std::min<std::size_t>(pop.size(), static_cast<std::size_t>(budget - run.evals));
        std::vector<ChainProposal> chains;
        std::vector<double> pulls;
        for (std::size_t k = 0; k < n; ++k) {
            double pull = 0.0;
            for (std::size_t i = 0; i < pop[k].size(); ++i) pull += std::fabs(pop[k][i] - st.start[i]);
            pulls.push_back(kSeedPull * pull / double(pop[k].size()));
            chains.push_back(decode_point(st.dims, st.calibrated, pop[k]));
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
            run.fold(results[k], st.source);
            if (better(results[k], st.best)) st.best = results[k];
            costs[k] = results[k].cost_value;
        }
        if (!whole) {
            st.done = true;
            return true;
        }
        st.es->tell(costs);
        if (st.es->step_extent() < 1e-4) st.done = true;
        return true;
    };
    bool improving = run.improving();  // from the seeds' cost
    if (strategies.size() == 2 && strategies[0].es && strategies[1].es &&
        budget - run.evals >= kRaceMinGenerations * kSearchPopulation) {
        for (int g = 0; g < kRaceGenerations; ++g)
            for (Strategy& st : strategies)
                if (live() && !st.done && !advance(st)) return false;
        if (better(strategies[1].best, strategies[0].best)) std::swap(strategies[0], strategies[1]);
    }
    Strategy& chosen = strategies[0];
    while (live() && !chosen.done && chosen.es && improving) {
        if (!advance(chosen)) return false;
        improving = run.improving();
    }

    // 5. Take out what does nothing, one move at a time, each trial against the
    //    chain as it then stands; a move that carried level gets it back once.
    auto idle_moves_out = [&]() -> bool {
        const std::size_t moves = without_each_move(run.best.chain, request.seed).size();
        std::size_t kept = 0;  // moves tried and found to matter
        const double limit = run.best.cost_value + kIdleStepCost;  // for all of them together
        const bool matched = run.converged();
        for (std::size_t i = 0; i < moves; ++i) {
            const std::vector<ChainProposal> trials = without_each_move(run.best.chain, request.seed);
            if (kept >= trials.size()) return true;
            const int source = run.best_source;
            ChainProposal trial = trials[kept];
            bool out_it_goes = false;
            for (int pass = 0; pass < 2 && !out_it_goes; ++pass) {
                if (progress.cancelled()) cancelled = true;
                if (cancelled || run.evals >= budget) return true;
                const Candidate before = run.best;
                Candidate t;
                if (!one(trial, source, t)) return false;
                out_it_goes = t.cost_value <= limit;
                if (out_it_goes) {
                    run.best = t;
                    if (matched && !run.converged()) {  // a matched master stays matched
                        run.best = before;
                        out_it_goes = false;
                    }
                }
                trial = with_gain_delta(trial, request.target.lufs - t.projected.integrated_lufs);
            }
            if (!out_it_goes) ++kept;
        }
        return true;
    };
    const bool at_budget = !run.converged() && run.evals >= budget;
    if (!cancelled && std::isfinite(run.best.cost_value) && !idle_moves_out()) return false;
    // The last line says the search is over: a plateau ends it short of the budget.
    if (!cancelled && run.evals < budget)
        progress.on_evaluation(run.evals, run.evals, run.best.cost_value, run.best.chain.residuals);

    result.proposal = run.best.chain;
    result.after = run.best.projected;
    result.cost = run.best.cost;
    result.search_cost = run.best.cost_value;
    result.evaluations = run.evals;
    result.cancelled = cancelled;
    result.stopped_at_budget = at_budget && !cancelled;
    result.seed_used = run.best_source == 1 ? "rules" : "analytic";
    out = std::move(result);
    return true;
}

}  // namespace sonora::analyze::master
