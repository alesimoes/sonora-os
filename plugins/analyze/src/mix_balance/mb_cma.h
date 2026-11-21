// SPDX-License-Identifier: GPL-3.0-or-later
//
// One CMA-ES run over [0, 1]^n with a stop test, on ADR-0309's core
// (cma_es.h, reused, not copied): the loop every Mix Balance stage shares.
// Offline only; allocates.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace sonora::analyze::mixbalance {

struct Minimum {
    std::vector<double> x;
    double cost = 0.0;
    int evals = 0;
    bool stopped = false;  // `stop` ended it before the step shrank or the budget ran out
};

using CostFn = std::function<double(const std::vector<double>&)>;
using StopFn = std::function<bool()>;

// Evaluates x0 first, then generations of 12 until `max_evals`, a step below
// 1e-3, or stop(). The best point seen is returned, so the result is never
// worse than x0.
Minimum minimise(const std::vector<double>& x0, double sigma, int max_evals, std::uint64_t seed, const StopFn& stop,
                 const CostFn& cost);

}  // namespace sonora::analyze::mixbalance
