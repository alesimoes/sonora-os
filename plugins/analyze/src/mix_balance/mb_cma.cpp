// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_cma.h"

#include <cmath>
#include <limits>

#include "cma_es.h"

namespace sonora::analyze::mixbalance {

Minimum minimise(const std::vector<double>& x0, double sigma, int max_evals, std::uint64_t seed, const StopFn& stop,
                 const CostFn& cost) {
    Minimum best;
    best.x = x0;
    best.cost = cost(x0);
    best.evals = 1;
    if (x0.empty()) return best;
    tonematch::CmaEs es(x0, sigma, 12, seed);
    while (best.evals < max_evals) {
        if (stop && stop()) {
            best.stopped = true;
            break;
        }
        const auto pop = es.ask();
        std::vector<double> costs(pop.size(), std::numeric_limits<double>::infinity());
        for (std::size_t i = 0; i < pop.size(); ++i) {
            costs[i] = cost(pop[i]);
            ++best.evals;
            if (std::isfinite(costs[i]) && costs[i] < best.cost) {
                best.cost = costs[i];
                best.x = pop[i];
            }
        }
        es.tell(costs);
        if (es.step_extent() < 1e-3) break;
    }
    return best;
}

}  // namespace sonora::analyze::mixbalance
