// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "mb_stages.h"

namespace sonora::analyze::mixbalance {
namespace {

struct Cell {
    std::size_t masker = 0;
    int band = 0;
    double db0 = 0.0;  // how far inside the window the maskee sat, before this track's change
};

constexpr std::size_t kMaxCells = 8;
constexpr double kDepthWeight = 0.25;   // a cut costs this per 6 dB: the minimum that reaches the goal wins
constexpr double kHpfHz = 40.0;
constexpr double kBellQMin = 1.0, kBellQMax = 6.0;

// The cells where `x` is the quieter track against a track `rule` lets it be
// cut for, worst first, with the other tracks' cuts already in `gains`.
std::vector<Cell> contested_cells(const MixModel& m, const MaskRule& rule, std::size_t x,
                                  const std::vector<ErbGains>& gains) {
    std::vector<Cell> cells;
    for (std::size_t i = 0; i < m.track_count(); ++i) {
        if (i == x || !rule.may_cut(m.track(x).id, m.track(i).id)) continue;
        for (int k = 0; k < kMaskingBands; ++k) {
            const CellStats s = cell_stats(m.track(i).levels, m.track(x).levels, k, float(gains[i][std::size_t(k)]),
                                           float(gains[x][std::size_t(k)]));
            if (s.both < kMinCoActive || s.contested == 0 || s.gap_sum < 0.0) continue;
            if (double(s.contested) / double(s.both) < kCandidateFraction) continue;
            const double db0 = s.inside / double(s.contested);
            if (db0 > kMaskingClearedDb) cells.push_back({i, k, db0});
        }
    }
    std::stable_sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) { return a.db0 > b.db0; });
    if (cells.size() > kMaxCells) cells.resize(kMaxCells);
    return cells;
}

// A body above the sub band with something contested under 85 Hz: rumble and
// leakage the track does not need (a high-pass is the one non-cut move).
bool wants_high_pass(const MixModel& m, std::size_t x, const std::vector<Cell>& cells) {
    bool sub_cell = false;
    for (const Cell& c : cells) sub_cell = sub_cell || c.band <= 1;
    if (!sub_cell) return false;
    double total = 0.0, above = 0.0;
    for (int k = 0; k < kMaskingBands; ++k) {
        const double e = m.track(x).lt[std::size_t(k)];
        total += e;
        if (masking_band_low_hz(k) >= 150.0) above += e;
    }
    return total > 0.0 && above / total >= 0.9;
}

class CellCost {
public:
    CellCost(const MixModel& m, std::size_t x, const std::vector<Cell>& cells, const std::vector<ErbGains>& gains,
             const MixTolerances& tol, const MixLimits& lim, double margin)
        : m_(m), x_(x), cells_(cells), gains_(gains), tol_(tol), lim_(lim), margin_(margin) {}

    double operator()(const EqSettings& eq) const {
        const ErbGains g = eq_gain_at_erb_db(eq);
        double cost = 0.0;
        for (const Cell& c : cells_) {
            // Judged at a share of the cut (StageContext::cut_margin): the render
            // must clear the cell, not the model.
            const CellStats s = cell_stats(m_.track(c.masker).levels, m_.track(x_).levels, c.band,
                                           float(gains_[c.masker][std::size_t(c.band)]),
                                           float(margin_ * g[std::size_t(c.band)]));
            // x louder on average than its masker is no longer the maskee.
            const double now = s.contested > 0 && s.gap_sum >= 0.0 ? s.inside / double(s.contested) : 0.0;
            const double goal = std::max(c.db0 - tol_.masking_improve_db, kMaskingClearedDb);
            cost += std::max(0.0, now - goal) / tol_.masking_improve_db;
        }
        double depth = 0.0;
        for (int i = 0; i < eq.n_bells; ++i) depth += -eq.bells[std::size_t(i)].gain_db;
        cost += kDepthWeight * depth / 6.0;
        // The total cut at any frequency stays within the hard limit.
        const double deepest = eq_deepest_cut_db(eq);
        if (deepest < -lim_.track_cut_db) cost += 1000.0 * (-lim_.track_cut_db - deepest);
        return cost;
    }

private:
    const MixModel& m_;
    std::size_t x_;
    const std::vector<Cell>& cells_;
    const std::vector<ErbGains>& gains_;
    const MixTolerances& tol_;
    const MixLimits& lim_;
    double margin_;
};

// Bells at the worst cells' bands, at least two ERB bands apart: a bell of Q 1
// to 2 spans about that much, so three of them cover a five-band overlap.
std::vector<int> pick_bands(const std::vector<Cell>& cells, int max_bells) {
    std::vector<int> bands;
    for (const Cell& c : cells) {
        bool apart = true;
        for (int b : bands) apart = apart && std::abs(b - c.band) >= 2;
        if (apart) bands.push_back(c.band);
        if (static_cast<int>(bands.size()) == max_bells) break;
    }
    return bands;
}

EqSettings decode(const EqSettings& base, const std::vector<int>& bands, const std::vector<double>& u) {
    EqSettings eq = base;
    eq.n_bells = static_cast<int>(bands.size());
    for (std::size_t i = 0; i < bands.size(); ++i) {
        Bell& b = eq.bells[i];
        b.freq = erb_band_centre_hz(bands[i]);
        b.gain_db = -6.0 * u[2 * i];
        b.q = kBellQMin * std::pow(kBellQMax / kBellQMin, u[2 * i + 1]);
    }
    return eq;
}

void prune(EqSettings& eq) {
    int kept = 0;
    for (int i = 0; i < eq.n_bells; ++i)
        if (eq.bells[std::size_t(i)].gain_db <= -0.5) eq.bells[std::size_t(kept++)] = eq.bells[std::size_t(i)];
    eq.n_bells = kept;
}

}  // namespace

void run_masking_stage(StageContext& c, const MaskRule& rule, std::vector<TrackPlan>& plans,
                       std::vector<ErbGains>& gains) {
    const MixModel& m = c.model;
    std::vector<std::pair<double, std::size_t>> order;
    for (std::size_t x = 0; x < m.track_count(); ++x) {
        if (m.track(x).id == rule.leader) continue;
        const auto cells = contested_cells(m, rule, x, gains);
        if (!cells.empty()) order.push_back({cells.front().db0, x});
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });

    for (const auto& entry : order) {
        if (c.stop && c.stop()) return;
        const std::size_t x = entry.second;
        std::vector<Cell> cells = contested_cells(m, rule, x, gains);
        if (cells.empty()) continue;
        TrackPlan plan;
        if (wants_high_pass(m, x, cells)) {
            plan.eq.hpf = true;
            plan.eq.hpf_freq = kHpfHz;
            gains[x] = eq_gain_at_erb_db(plan.eq);
            cells = contested_cells(m, rule, x, gains);
        }
        const std::vector<int> bands = pick_bands(cells, std::min(kMaxCutsPerTrack, c.lim.track_eq_bands));
        if (!bands.empty()) {
            const CellCost cost(m, x, cells, gains, c.tol, c.lim, c.cut_margin);
            const double before = cost(plan.eq);
            std::vector<double> x0(2 * bands.size());
            for (std::size_t i = 0; i < bands.size(); ++i) {
                x0[2 * i] = 0.5;
                x0[2 * i + 1] = 0.3;
            }
            const Minimum best =
                minimise(x0, 0.3, 300, c.seed + x, c.stop, [&](const std::vector<double>& u) { return cost(decode(plan.eq, bands, u)); });
            c.evals += best.evals;
            EqSettings eq = decode(plan.eq, bands, best.x);
            prune(eq);
            round_eq(eq);
            // Kept only when it clears something: a cut that gains nothing is harm.
            if (eq.n_bells > 0 && cost(eq) + 0.1 < before) {
                plan.eq = eq;
                for (const Cell& cell : cells) {
                    const std::string& id = m.track(cell.masker).id;
                    if (plan.unmasks.size() < 3 && std::find(plan.unmasks.begin(), plan.unmasks.end(), id) == plan.unmasks.end())
                        plan.unmasks.push_back(id);
                }
            } else {
                plan.eq.n_bells = 0;
            }
        }
        plans[x] = plan;
        gains[x] = plan.eq.any() ? eq_gain_at_erb_db(plan.eq) : ErbGains{};
    }
}

}  // namespace sonora::analyze::mixbalance
