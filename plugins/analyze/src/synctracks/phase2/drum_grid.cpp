// SPDX-License-Identifier: GPL-3.0-or-later
//
// DrumGrid: the continuous piecewise-linear g(k) of design 18.3.
#include <algorithm>

#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks::phase2 {

namespace {

// The segment index j with knot_k[j] <= k < knot_k[j + 1], clamped to the ends.
std::size_t segment_k(const DrumGrid& g, double k) {
    const auto it = std::upper_bound(g.knot_k.begin(), g.knot_k.end(), k, [](double x, int kk) { return x < double(kk); });
    std::size_t j = it == g.knot_k.begin() ? 0 : std::size_t(it - g.knot_k.begin()) - 1;
    return std::min(j, g.knot_k.size() - 2);
}

}  // namespace

double DrumGrid::at(double k) const {
    if (knot_k.empty()) return 0.0;
    if (knot_k.size() == 1) return knot_t[0];
    const std::size_t j = segment_k(*this, k);
    const double span = double(knot_k[j + 1] - knot_k[j]);
    const double p = span > 0.0 ? (knot_t[j + 1] - knot_t[j]) / span : 0.0;
    return knot_t[j] + p * (k - knot_k[j]);
}

double DrumGrid::position(double t) const {
    if (knot_k.size() < 2) return 0.0;
    const auto it = std::upper_bound(knot_t.begin(), knot_t.end(), t);
    std::size_t j = it == knot_t.begin() ? 0 : std::size_t(it - knot_t.begin()) - 1;
    j = std::min(j, knot_t.size() - 2);
    const double dt = knot_t[j + 1] - knot_t[j];
    if (dt <= 0.0) return double(knot_k[j]);
    return knot_k[j] + (t - knot_t[j]) * double(knot_k[j + 1] - knot_k[j]) / dt;
}

std::vector<double> DrumGrid::beat_times() const {
    std::vector<double> out;
    out.reserve(std::size_t(std::max(0, beats)));
    for (int k = 0; k < beats; ++k) out.push_back(at(double(k)));
    return out;
}

int DrumGrid::window_of(double k) const {
    if (knot_k.size() < 2 || k < knot_k.front() || k > knot_k.back()) return -1;
    return int(segment_k(*this, k));
}

const char* runover_kind_name(RunOverKind k) { return k == RunOverKind::on_snare ? "on_snare" : "rushed"; }

}  // namespace sonora::analyze::synctracks::phase2
