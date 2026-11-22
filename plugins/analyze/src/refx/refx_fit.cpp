// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_fit.h"

#include <utility>

#include "cma_es.h"
#include "refx_grades.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::refx {

namespace {

constexpr double kGoodEnough = 0.5;  // rms of the distances: half the tolerance, well inside Matched
constexpr double kSigma = 0.2;        // of the unit axis: warm starts are close
constexpr double kConverged = 1e-3;

class Evaluator {
public:
    Evaluator(const FitRequest& req, RefxChainRenderer& renderer, RefxDescriptor& descriptor, const RunOptions& run)
        : req_(req), renderer_(renderer), descriptor_(descriptor), run_(run) {}

    // The cost of `values`; false only on a failure or a cancel.
    bool evaluate(const std::vector<double>& values, double& cost, std::vector<Term>& terms, std::string& error) {
        if (run_.cancel && run_.cancel->load()) {
            error = "cancelled";
            return false;
        }
        RefxStereo rendered;
        if (!renderer_.render({step_for(*req_.slot, req_.role, values, true)}, req_.source, rendered, error))
            return false;
        ++renders;
        // Our own render holds nothing of other stems: -60 dB, not 0, which the
        // time-based descriptors would refuse as a stem that is all leakage.
        RefxStemAudio stem{req_.role, std::move(rendered), -60.0, 1.0};
        RefxEffect got;
        terms.clear();
        if (!descriptor_.describe(stem, req_.tempo_bpm, got, error)) return false;
        if (got.grade != RefxGrade::NotReached && !req_.slot->compare(req_.target, got, terms)) terms.clear();
        cost = cost_of(terms);
        return true;
    }
    int renders = 0;

private:
    const FitRequest& req_;
    RefxChainRenderer& renderer_;
    RefxDescriptor& descriptor_;
    const RunOptions& run_;
};

std::vector<double> values_of(const Slot& slot, const std::vector<double>& unit) {
    std::vector<double> v;
    for (std::size_t i = 0; i < unit.size(); ++i) v.push_back(to_value(slot.specs()[i], unit[i]));
    return v;
}

}  // namespace

RefxChainStep step_for(const Slot& slot, RefxRole role, const std::vector<double>& values, bool measuring) {
    RefxChainStep s;
    s.role = role;
    s.plugin_id = slot.plugin_id();
    s.params = slot.fixed(measuring);
    for (std::size_t i = 0; i < values.size(); ++i) s.params.push_back({slot.specs()[i].id, values[i]});
    return s;
}

bool fit_slot(const FitRequest& req, RefxChainRenderer& renderer, RefxDescriptor& descriptor, const RunOptions& run,
              Fit& out, std::string& error) {
    Evaluator ev(req, renderer, descriptor, run);
    const auto& specs = req.slot->specs();
    const std::vector<double> start = req.slot->start(req.target);
    std::vector<double> x0;
    for (std::size_t i = 0; i < specs.size(); ++i) x0.push_back(to_unit(specs[i], start[i]));

    Fit best;
    best.values = values_of(*req.slot, x0);
    if (!ev.evaluate(best.values, best.cost, best.terms, error)) return false;

    // A start that is already well inside every tolerance is the answer.
    if (best.cost > kGoodEnough && !x0.empty()) {
        tonematch::CmaEs cma(x0, kSigma, kSearchPopulation, req.seed);
        while (ev.renders < req.max_renders && best.cost > kGoodEnough && cma.step_extent() > kConverged) {
            if (req.out_of_time && req.out_of_time()) {
                best.stopped_for_time = true;
                break;
            }
            const auto pop = cma.ask();
            std::vector<double> costs;
            for (const auto& x : pop) {
                if (ev.renders >= req.max_renders) break;
                double c = 0.0;
                std::vector<Term> terms;
                const std::vector<double> v = values_of(*req.slot, x);
                if (!ev.evaluate(v, c, terms, error)) return false;
                costs.push_back(c);
                if (c < best.cost) best = {v, std::move(terms), c, 0, false};
            }
            if (costs.size() < pop.size()) break;  // budget ended mid-generation
            cma.tell(costs);
        }
    }
    best.renders = ev.renders;
    out = std::move(best);
    return true;
}

}  // namespace sonora::analyze::refx
