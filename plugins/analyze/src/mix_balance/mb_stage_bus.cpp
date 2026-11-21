// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>

#include "mb_stages.h"

namespace sonora::analyze::mixbalance {
namespace {

double log_map(double u, double lo, double hi) { return lo * std::pow(hi / lo, u); }

// A surrogate step the multiband can reach: the real ceiling is 4 dB, and
// the surrogate is allowed 0.4 dB less so a modest model error stays inside.
constexpr double kSurrogateGrMarginDb = 0.4;

EqSettings decode_bus_eq(const std::vector<double>& u, const MixLimits& lim) {
    const double g = lim.bus_eq_db;
    EqSettings eq;
    eq.low_shelf = true;
    eq.low_gain_db = g * (2.0 * u[0] - 1.0);
    eq.low_freq = log_map(u[1], 40.0, 400.0);
    eq.n_bells = 2;
    eq.bells[0] = {log_map(u[3], 100.0, 1200.0), g * (2.0 * u[2] - 1.0), log_map(u[4], 0.5, 3.0)};
    eq.bells[1] = {log_map(u[6], 600.0, 8000.0), g * (2.0 * u[5] - 1.0), log_map(u[7], 0.5, 3.0)};
    eq.high_shelf = true;
    eq.high_gain_db = g * (2.0 * u[8] - 1.0);
    eq.high_freq = log_map(u[9], 2500.0, 16000.0);
    return eq;
}

// Bands that would be inaudible (under 0.3 dB) are not proposed.
void prune_bus_eq(EqSettings& eq) {
    constexpr double kMin = 0.3;
    if (std::fabs(eq.low_gain_db) < kMin) eq.low_shelf = false;
    if (std::fabs(eq.high_gain_db) < kMin) eq.high_shelf = false;
    int kept = 0;
    for (int i = 0; i < eq.n_bells; ++i)
        if (std::fabs(eq.bells[std::size_t(i)].gain_db) >= kMin) eq.bells[std::size_t(kept++)] = eq.bells[std::size_t(i)];
    eq.n_bells = kept;
}

double spectrum_cost(const MixBandSet& spectrum, const MixBandArray& bias, const MixBandArray& target, double tol) {
    MixBandArray s{}, dev{};
    for (std::size_t b = 0; b < kMixBands; ++b) s[b] = spectrum.db[b] + bias[b];
    spectrum_deviation(s, target, dev);
    double sum = 0.0;
    for (double d : dev) sum += (d / tol) * (d / tol);
    return sum / double(kMixBands);
}

}  // namespace

void spectrum_deviation(const MixBandArray& a, const MixBandArray& b, MixBandArray& dev) {
    double ma = 0.0, mb = 0.0;
    for (std::size_t i = 0; i < kMixBands; ++i) {
        ma += a[i];
        mb += b[i];
    }
    ma /= double(kMixBands);
    mb /= double(kMixBands);
    for (std::size_t i = 0; i < kMixBands; ++i) dev[i] = (a[i] - ma) - (b[i] - mb);
}

bool run_bus_eq_stage(StageContext& c, const BusBase& base, const MixBandArray& target_spectrum,
                      const MixBandArray& bias_spectrum, EqSettings& out) {
    const ErbGains zero{};
    const Prediction p0 = c.model.predict(base, zero, nullptr);
    if (!p0.spectrum.valid) return false;
    MixBandArray s0{}, dev{};
    for (std::size_t b = 0; b < kMixBands; ++b) s0[b] = p0.spectrum.db[b] + bias_spectrum[b];
    spectrum_deviation(s0, target_spectrum, dev);
    double worst = 0.0, mean_abs = 0.0;
    for (double d : dev) {
        worst = std::max(worst, std::fabs(d));
        mean_abs += std::fabs(d) / double(kMixBands);
    }
    // Inside half the tolerance there is nothing worth a band.
    if (worst <= 0.5 * c.tol.band_db && mean_abs <= 0.5 * c.tol.band_mean_abs_db) return false;

    const double reg_scale = 4.0 * c.lim.bus_eq_db;
    auto cost = [&](const EqSettings& eq) {
        const Prediction p = c.model.predict(base, eq_gain_at_erb_db(eq), nullptr);
        if (!p.spectrum.valid) return 1e6;
        double reg = std::fabs(eq.low_gain_db) + std::fabs(eq.high_gain_db);
        for (int i = 0; i < eq.n_bells; ++i) reg += std::fabs(eq.bells[std::size_t(i)].gain_db);
        return spectrum_cost(p.spectrum, bias_spectrum, target_spectrum, c.tol.band_db) + 0.3 * reg / reg_scale;
    };
    auto cost_u = [&](const std::vector<double>& u) { return cost(decode_bus_eq(u, c.lim)); };

    // A graphic-eq guess: the correction each band needs, shifted so it fits
    // inside the limit (only the shape matters, the output trim restores the
    // level), laid on the four bands (low shelf: sub and low; bell 1: low-mid;
    // bell 2: mid and upper-mid; high shelf: presence and above). CMA-ES
    // refines it; from the middle alone it settles on one cut, since boosting
    // the rest takes three coordinated moves none of which pays alone.
    MixBandArray need{};
    double lo = 1e9, hi = -1e9;
    for (std::size_t b = 0; b < kMixBands; ++b) {
        need[b] = -dev[b];
        lo = std::min(lo, need[b]);
        hi = std::max(hi, need[b]);
    }
    const double shift = -0.5 * (lo + hi), lim = c.lim.bus_eq_db;
    auto fit = [&](std::initializer_list<std::size_t> bands) {
        double m = 0.0;
        for (std::size_t b : bands) m += need[b] + shift;
        m /= double(bands.size());
        return 0.5 * (std::min(lim, std::max(-lim, m)) / lim + 1.0);
    };
    auto inv_log = [](double v, double a, double b) { return std::log(v / a) / std::log(b / a); };
    const std::vector<double> guess = {fit({0, 1}), inv_log(150.0, 40.0, 400.0), fit({2}),  inv_log(250.0, 100.0, 1200.0),
                                       inv_log(1.0, 0.5, 3.0), fit({3, 4}), inv_log(1300.0, 600.0, 8000.0),
                                       inv_log(0.7, 0.5, 3.0), fit({5, 6, 7}), inv_log(3500.0, 2500.0, 16000.0)};
    const std::vector<double> centre(10, 0.5);
    struct Start {
        const std::vector<double>& x;
        double sigma;
    };
    Minimum best;
    best.cost = 1e18;
    int run = 0;
    for (const Start& s : {Start{guess, 0.15}, Start{guess, 0.3}, Start{centre, 0.3}}) {
        const Minimum m = minimise(s.x, s.sigma, 400, c.seed + std::uint64_t(run++), c.stop, cost_u);
        c.evals += m.evals;
        if (m.cost < best.cost) best = m;
        if (m.stopped) break;
    }
    EqSettings eq = decode_bus_eq(best.x, c.lim);
    prune_bus_eq(eq);
    round_eq(eq);
    if (!eq.low_shelf && !eq.high_shelf && eq.n_bells == 0) return false;
    if (cost(eq) + 0.05 >= cost(EqSettings{})) return false;
    out = eq;
    return true;
}

bool run_multiband_stage(StageContext& c, const BusBase& base, const ErbGains& bus_gain, const MixTarget& target,
                         const MixBandArray& bias_spectrum, const MixBandArray& bias_dynamics, MultibandSettings& out) {
    const Prediction p0 = c.model.predict(base, bus_gain, nullptr);
    if (!p0.dynamics.valid || !p0.spectrum.valid) return false;
    std::array<bool, 4> active{};
    bool any = false;
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t b = 2 * i; b < 2 * i + 2; ++b)
            if (p0.dynamics.db[b] + bias_dynamics[b] - target.curve.dynamics_db[b] > 0.5 * c.tol.dynamics_db) {
                active[i] = true;
                any = true;
            }
    if (!any) return false;

    const auto range = c.model.group_level_range(base, bus_gain);
    const double gr_cap = c.lim.multiband_max_gr_db - kSurrogateGrMarginDb;
    auto decode = [&](const std::vector<double>& u) {
        MultibandSettings mb;
        std::size_t at = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            if (!active[i]) continue;
            const double lo = range[i][0] - 3.0, hi = range[i][1] + 1.0;
            mb.band[i].threshold_db = lo + u[at] * (hi - lo);
            mb.band[i].ratio = 1.0 + (c.lim.multiband_ratio - 1.0) * u[at + 1];
            at += 2;
        }
        return mb;
    };
    auto cost = [&](const MultibandSettings& mb) {
        const Prediction p = c.model.predict(base, bus_gain, &mb);
        if (!p.dynamics.valid || !p.spectrum.valid) return 1e6;
        double dyn = 0.0, reg = 0.0, over = 0.0;
        for (std::size_t b = 0; b < kMixBands; ++b) {
            const double d = (p.dynamics.db[b] + bias_dynamics[b] - target.curve.dynamics_db[b]) / c.tol.dynamics_db;
            dyn += d * d / double(kMixBands);
        }
        for (std::size_t i = 0; i < 4; ++i) {
            over += std::max(0.0, p.peak_gr_db[i] - gr_cap) / gr_cap;
            reg += mb.band[i].ratio - 1.0;
        }
        // The multiband must not undo the bus eq's work on the balance.
        const double spec = spectrum_cost(p.spectrum, bias_spectrum, target.curve.spectrum_db, c.tol.band_db);
        return dyn + 0.5 * spec + 20.0 * over + 0.02 * reg;
    };
    std::size_t dims = 0;
    for (bool a : active) dims += a ? 2 : 0;
    const std::vector<double> x0(dims, 0.5);
    const Minimum m = minimise(x0, 0.3, 500, c.seed + 7, c.stop, [&](const std::vector<double>& u) { return cost(decode(u)); });
    c.evals += m.evals;
    MultibandSettings mb = decode(m.x);
    const Prediction p = c.model.predict(base, bus_gain, &mb);
    // A band that barely compresses is not worth a visible knob.
    for (std::size_t i = 0; i < 4; ++i)
        if (mb.band[i].ratio < 1.15 || p.peak_gr_db[i] < 0.3) mb.band[i] = BandComp{};
    round_multiband(mb);
    if (!mb.any() || cost(mb) + 0.05 >= cost(MultibandSettings{})) return false;
    out = mb;
    return true;
}

}  // namespace sonora::analyze::mixbalance
