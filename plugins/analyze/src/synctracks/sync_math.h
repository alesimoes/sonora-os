// SPDX-License-Identifier: GPL-3.0-or-later
//
// Robust statistics shared by the Sync Tracks stages: medians, weighted
// medians and MADs. Deterministic for a given input order (ties broken by
// the stable sort), so the report is the same byte for byte (I9).
#pragma once

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>
#include <vector>

namespace sonora::analyze::synctracks {

inline double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    const std::size_t h = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(h), v.end());
    if (v.size() % 2) return v[h];
    const double hi = v[h];
    return 0.5 * (hi + *std::max_element(v.begin(), v.begin() + std::ptrdiff_t(h)));
}

// The lower weighted median: the smallest value whose cumulative weight
// reaches half the total. Non-positive weights count as nothing.
inline double weighted_median(const std::vector<double>& v, const std::vector<double>& w) {
    if (v.empty()) return 0.0;
    std::vector<std::size_t> idx(v.size());
    std::iota(idx.begin(), idx.end(), std::size_t(0));
    std::stable_sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return v[a] < v[b]; });
    double total = 0.0;
    for (double x : w) total += std::max(0.0, x);
    if (!(total > 0.0)) return median_of(v);
    double acc = 0.0;
    for (std::size_t k : idx) {
        acc += std::max(0.0, w[k]);
        if (acc >= 0.5 * total) return v[k];
    }
    return v[idx.back()];
}

inline double weighted_mad(const std::vector<double>& v, const std::vector<double>& w, double centre) {
    std::vector<double> d(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) d[i] = std::fabs(v[i] - centre);
    return weighted_median(d, w);
}

inline double ms_to_frames(double rate, double ms) { return rate * ms / 1000.0; }

}  // namespace sonora::analyze::synctracks
