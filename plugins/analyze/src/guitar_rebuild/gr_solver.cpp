// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_solver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "gr_render.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

constexpr std::size_t kN = 2;  // body send, presence send
constexpr double kSendMinDb = -40.0, kSendMaxDb = 6.0;
constexpr double kDropSendDb = -30.0;  // a layer this quiet is not worth a bus
constexpr double kResonanceActDb = 2.0;
using Vec = std::array<double, kN>;
using Bells = std::vector<api::RebuildEqBand>;

double round_to(double v, double step) { return std::round(v / step) * step; }
double clampd(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }

struct Shape {
    double notch_hz = 3300.0, notch_db = -3.0;
    double drive_body = 6.0, drive_pres = 9.0;
    double width_pct = 100.0;
};

Shape shape_of(const SignalMeasure& cur, const api::RebuildMeasure& t) {
    Shape s;
    if (cur.resonance_db >= kResonanceActDb) {
        s.notch_hz = std::round(cur.resonance_hz);
        s.notch_db = -round_to(clampd(cur.resonance_db, 3.0, 9.0), 0.1);
    }
    const double d = clampd(6.0 + (cur.m.crest_db - t.crest_db), 0.0, 18.0);
    s.drive_body = round_to(d, 0.1);
    s.drive_pres = round_to(std::min(24.0, d + 3.0), 0.1);
    const auto P = static_cast<std::size_t>(api::RebuildRegion::Presence), B = static_cast<std::size_t>(api::RebuildRegion::Bite);
    if (cur.m.side_db[P] > -50.0) {  // there is a side to widen
        const double d_side = 0.5 * ((t.side_db[P] - cur.m.side_db[P]) + (t.side_db[B] - cur.m.side_db[B]));
        s.width_pct = std::round(clampd(100.0 * std::pow(10.0, d_side / 20.0), 100.0, api::kMaxRebuildWidthPct));
    }
    return s;
}

api::RebuildProposal proposal_of(const Bells& bells, const Vec& x, const Shape& s, bool drop_quiet) {
    api::RebuildProposal p;
    p.corrective_eq = bells;
    api::RebuildLayer body;
    body.name = "Gtr Body";
    body.low_hz = 110.0;
    body.high_hz = 1000.0;  // AS EQ's low-pass starts at 1 kHz
    body.drive_db = s.drive_body;
    body.send_db = round_to(x[0], 0.1);
    api::RebuildLayer pres;
    pres.name = "Gtr Presence";
    pres.low_hz = 1600.0;
    pres.high_hz = 5200.0;
    pres.notch = true;
    pres.notch_hz = s.notch_hz;
    pres.notch_db = s.notch_db;
    pres.notch_q = 2.0;
    pres.drive_db = s.drive_pres;
    pres.width_pct = s.width_pct;
    pres.send_db = round_to(x[1], 0.1);
    for (const auto& l : {body, pres})
        if (!drop_quiet || l.send_db > kDropSendDb) p.layers.push_back(l);
    return p;
}

bool solve_2(double a00, double a01, double a11, double b0, double b1, Vec& out) {
    const double det = a00 * a11 - a01 * a01;
    if (std::fabs(det) < 1e-12) return false;
    out[0] = (b0 * a11 - a01 * b1) / det;
    out[1] = (a00 * b1 - a01 * b0) / det;
    return true;
}

double sum_sq(const std::vector<double>& r) {
    double s = 0.0;
    for (double v : r) s += v * v;
    return s;
}

class Solver {
public:
    Solver(const StereoBuffer& g, const SignalMeasure& cur, const api::RebuildMeasure& t, const SolveOptions& o)
        : guitar_(g), cur_(cur), t_(t), opt_(o), shape_(shape_of(cur, t)) {}

    bool run(SendSolution& out, bool& cancelled, std::string& error);

private:
    bool render_all(const Vec& x, SignalMeasure& m, std::string& error);
    void residuals(const SignalMeasure& m, const Vec& x, std::vector<double>& r) const;
    bool descend(Vec& x, bool& cancelled, std::string& error);
    Vec seed() const;

    const StereoBuffer& guitar_;
    const SignalMeasure& cur_;
    const api::RebuildMeasure& t_;
    const SolveOptions& opt_;
    Shape shape_;
    ProposalRenderer renderer_;
    StereoBuffer out_;

public:
    std::vector<api::RebuildLayer> layers_for(const Vec& x) const { return proposal_of({}, x, shape_, true).layers; }
};

bool Solver::render_all(const Vec& x, SignalMeasure& m, std::string& error) {
    return renderer_.render(proposal_of({}, x, shape_, false), guitar_, out_, error) && measure_signal(out_, m, error);
}

Vec Solver::seed() const {
    using R = api::RebuildRegion;
    auto d = [&](R r) { return t_.band_db[static_cast<std::size_t>(r)] - cur_.m.band_db[static_cast<std::size_t>(r)]; };
    return {-16.0 + 2.0 * std::max(d(R::Body), 0.0), -14.0 + 2.0 * std::max(std::max(d(R::Presence), d(R::Bite)), 0.0)};
}

// What the layers alone can be judged on: they add power, so only a band the
// guitar lacks (under its target) is theirs to fill; the match filter shapes
// the rest. Loudness, mono and new resonances count in full.
void Solver::residuals(const SignalMeasure& m, const Vec& x, std::vector<double>& r) const {
    r.clear();
    for (std::size_t i = 1; i < 5; ++i) r.push_back(std::max(0.0, t_.band_db[i] - m.m.band_db[i]));
    r.push_back(3.0 * (m.lufs - cur_.lufs));
    double new_res = 0.0;
    for (std::size_t i = 0; i < m.prominence_db.size() && i < cur_.prominence_db.size(); ++i)
        if (cur_.prominence_db[i] <= kResonanceLimitDb) new_res = std::max(new_res, m.prominence_db[i] - (kResonanceLimitDb - 1.0));
    r.push_back(std::max(0.0, new_res));
    r.push_back(5.0 * std::max(0.0, 0.85 - m.low_mono_correlation));
    for (double v : x) r.push_back(0.02 * (v + 20.0));  // an unneeded layer sinks, it is not pushed up
}

bool Solver::descend(Vec& x, bool& cancelled, std::string& error) {
    std::vector<double> r0, r1;
    SignalMeasure m0, m1;
    if (!render_all(x, m0, error)) return false;
    residuals(m0, x, r0);
    double cost = sum_sq(r0), mu = 0.1;
    for (int it = 0; it < opt_.iterations; ++it) {
        if (opt_.cancel && opt_.cancel->load()) return cancelled = true;
        std::array<std::vector<double>, kN> jac;
        for (std::size_t i = 0; i < kN; ++i) {
            Vec xp = x;
            const double h = xp[i] + 1.0 <= kSendMaxDb ? 1.0 : -1.0;
            xp[i] += h;
            if (!render_all(xp, m1, error)) return false;
            residuals(m1, xp, r1);
            jac[i].resize(r0.size());
            for (std::size_t k = 0; k < r0.size(); ++k) jac[i][k] = (r1[k] - r0[k]) / h;
        }
        auto dot = [&](std::size_t i, std::size_t j) {
            double s = 0.0;
            for (std::size_t k = 0; k < r0.size(); ++k) s += jac[i][k] * jac[j][k];
            return s;
        };
        auto grad = [&](std::size_t i) {
            double s = 0.0;
            for (std::size_t k = 0; k < r0.size(); ++k) s += jac[i][k] * r0[k];
            return s;
        };
        bool accepted = false;
        for (int attempt = 0; attempt < 4 && !accepted; ++attempt) {
            Vec step{};
            const double a00 = dot(0, 0), a11 = dot(1, 1);
            if (!solve_2(a00 + mu * (a00 + 1e-3), dot(0, 1), a11 + mu * (a11 + 1e-3), -grad(0), -grad(1), step)) {
                mu *= 10.0;
                continue;
            }
            Vec xn = {clampd(x[0] + step[0], kSendMinDb, kSendMaxDb), clampd(x[1] + step[1], kSendMinDb, kSendMaxDb)};
            if (!render_all(xn, m1, error)) return false;
            residuals(m1, xn, r1);
            if (sum_sq(r1) < cost) {
                const double gain = cost - sum_sq(r1);
                x = xn;
                r0 = r1;
                cost = sum_sq(r1);
                mu = std::max(mu / 3.0, 1e-4);
                accepted = true;
                if (gain < 1e-3) return true;
            } else {
                mu *= 4.0;
            }
        }
        if (!accepted) break;
    }
    return true;
}

bool Solver::run(SendSolution& out, bool& cancelled, std::string& error) {
    Vec x = seed();
    if (!descend(x, cancelled, error)) return false;
    if (cancelled) return true;
    out.layers = layers_for(x);
    return true;
}

}  // namespace

bool solve_layer_sends(const StereoBuffer& guitar, const SignalMeasure& current, const api::RebuildMeasure& target,
                       const SolveOptions& opt, SendSolution& out, bool& cancelled, std::string& error) {
    cancelled = false;
    Solver s(guitar, current, target, opt);
    return s.run(out, cancelled, error);
}

}  // namespace sonora::analyze::guitar_rebuild
