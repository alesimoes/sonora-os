// SPDX-License-Identifier: GPL-3.0-or-later
//
// CMA-ES (covariance matrix adaptation evolution strategy), written out here
// so the search needs no new dependency (ADR-0309 §4). N. Hansen, "The CMA
// Evolution Strategy: A Tutorial", arXiv:1604.00772, 2016: weighted
// recombination, cumulative step-size adaptation, rank-one and rank-mu
// covariance updates, the eigen decomposition by Jacobi rotations (the
// dimension here is about twenty, so its cost is nothing next to a render).
//
// Box-constrained to [0, 1]^n by repair: a sample is clipped before it is
// evaluated and the clipped point is what the update sees. Deterministic
// for a seed: the generator is std::mt19937_64 (fixed by the standard) and
// the normal deviates are our own Box-Muller, because std::normal_distribution
// differs between standard libraries.
//
// Usage: ask() gives the generation's candidates, the caller evaluates them
// (lower is better) and tell()s the costs. Offline only; allocates.
#pragma once

#include <cstdint>
#include <random>
#include <vector>

namespace sonora::analyze::tonematch {

class CmaEs {
public:
    // `mean` in [0, 1]^n, `sigma` the initial step (0.3 spans a third of the box).
    CmaEs(std::vector<double> mean, double sigma, int population, std::uint64_t seed);
    // A step per axis (ADR-0310: a predictor's confidence): the initial
    // covariance is diag(sigmas^2), so a confident axis starts narrow and an
    // unsure one wide. `sigmas` has one entry per axis, each in (0, 1].
    CmaEs(std::vector<double> mean, const std::vector<double>& sigmas, int population, std::uint64_t seed);

    int dimension() const { return n_; }
    int population() const { return lambda_; }

    // The next generation: population() points, clipped to [0, 1]^n.
    std::vector<std::vector<double>> ask();
    // The costs of the points ask() returned, in the same order. Non-finite
    // costs rank last.
    void tell(const std::vector<double>& costs);

    // A step smaller than this on every axis has converged.
    double step_extent() const;

private:
    double normal();
    void eigen();

    int n_, lambda_, mu_;
    std::vector<double> w_;
    double mueff_ = 0.0, cc_ = 0.0, cs_ = 0.0, c1_ = 0.0, cmu_ = 0.0, damps_ = 0.0, chi_n_ = 0.0;
    std::vector<double> mean_, pc_, ps_, d_;
    std::vector<std::vector<double>> c_, b_;  // covariance, eigenvectors (columns of b_)
    double sigma_;
    int generation_ = 0;
    std::vector<std::vector<double>> pop_;
    std::mt19937_64 rng_;
};

}  // namespace sonora::analyze::tonematch
