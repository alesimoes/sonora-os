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

struct Weights {
    double band = 1.0, fizz = 2.0, loud = 3.0, mud = 1.0, harsh = 1.0, reson = 1.0, mono = 5.0;
};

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

struct Round {
    Bells bells;
    Vec x{};
    CriteriaResult criteria;
    FineEq fine;
    FineCurve rendered;
    SignalMeasure measure;
    bool valid = false;
};

class Solver {
public:
    Solver(const StereoBuffer& g, const SignalMeasure& cur, const FineCurve& cf, const api::RebuildMeasure& t, const FineCurve& tf, const SolveOptions& o)
        : guitar_(g), cur_(cur), cf_(cf), t_(t), tf_(tf), opt_(o), shape_(shape_of(cur, t)) {}

    bool run(SolveResult& res, bool& cancelled, std::string& error);
    int renders() const { return renders_; }

private:
    bool render_all(const Bells& b, const Vec& x, SignalMeasure& m, bool drop, std::string& error);
    void residuals(const SignalMeasure& m, const Vec& x, std::vector<double>& r) const;
    bool descend(const Bells& bells, Vec& x, bool& cancelled, std::string& error);
    bool judge(const Bells& bells, const Vec& x, Round& out, std::string& error);
    Bells refit(const Bells& bells, const Round& at) const;
    Vec seed() const;

    const StereoBuffer& guitar_;
    const SignalMeasure& cur_;
    const FineCurve& cf_;
    const api::RebuildMeasure& t_;
    const FineCurve& tf_;
    const SolveOptions& opt_;
    Shape shape_;
    Weights w_;
    ProposalRenderer renderer_;
    StereoBuffer out_;
    int renders_ = 0;
};

bool Solver::render_all(const Bells& b, const Vec& x, SignalMeasure& m, bool drop, std::string& error) {
    ++renders_;
    return renderer_.render(proposal_of(b, x, shape_, drop), guitar_, out_, error) && measure_signal(out_, m, error);
}

Vec Solver::seed() const {
    using R = api::RebuildRegion;
    auto d = [&](R r) { return t_.band_db[static_cast<std::size_t>(r)] - cur_.m.band_db[static_cast<std::size_t>(r)]; };
    return {-16.0 + 2.0 * std::max(d(R::Body), 0.0), -14.0 + 2.0 * std::max(std::max(d(R::Presence), d(R::Bite)), 0.0)};
}

void Solver::residuals(const SignalMeasure& m, const Vec& x, std::vector<double>& r) const {
    r.clear();
    for (std::size_t i = 0; i < 5; ++i) r.push_back(w_.band * (m.m.band_db[i] - t_.band_db[i]));
    const auto F = static_cast<std::size_t>(api::RebuildRegion::Fizz);
    r.push_back(w_.fizz * std::max(0.0, m.m.band_db[F] - t_.band_db[F] + 0.3));
    r.push_back(w_.loud * (m.lufs - cur_.lufs));
    r.push_back(w_.mud * std::max(0.0, m.m.mud_index_db - t_.mud_index_db + 0.3));
    r.push_back(w_.harsh * std::max(0.0, m.m.harsh_index_db - t_.harsh_index_db + 0.3));
    double new_res = 0.0;
    for (std::size_t i = 0; i < m.prominence_db.size() && i < cur_.prominence_db.size(); ++i)
        if (cur_.prominence_db[i] <= kResonanceLimitDb) new_res = std::max(new_res, m.prominence_db[i] - (kResonanceLimitDb - 1.0));
    r.push_back(w_.reson * std::max(0.0, new_res));
    r.push_back(w_.mono * std::max(0.0, kLowMonoMin + 0.05 - m.low_mono_correlation));
    for (double v : x) r.push_back(0.02 * (v + 20.0));  // an unneeded layer sinks, it is not pushed up
}

bool Solver::descend(const Bells& bells, Vec& x, bool& cancelled, std::string& error) {
    std::vector<double> r0, r1;
    SignalMeasure m0, m1;
    if (!render_all(bells, x, m0, false, error)) return false;
    residuals(m0, x, r0);
    double cost = sum_sq(r0), mu = 0.1;
    for (int it = 0; it < opt_.iterations; ++it) {
        if (opt_.cancel && opt_.cancel->load()) return cancelled = true;
        std::array<std::vector<double>, kN> jac;
        for (std::size_t i = 0; i < kN; ++i) {
            Vec xp = x;
            const double h = xp[i] + 1.0 <= kSendMaxDb ? 1.0 : -1.0;
            xp[i] += h;
            if (!render_all(bells, xp, m1, false, error)) return false;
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
            if (!render_all(bells, xn, m1, false, error)) return false;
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

// Renders what Apply would make and judges it against every criterion.
bool Solver::judge(const Bells& bells, const Vec& x, Round& out, std::string& error) {
    out.bells = bells;
    out.x = x;
    if (!render_all(bells, x, out.measure, true, error)) return false;
    if (!measure_fine(out_, false, out.rendered, error)) return false;
    out.criteria = evaluate_criteria(t_, cur_, out.measure, opt_.tolerance_db);
    out.fine.residual_db.resize(tf_.db.size());
    for (std::size_t i = 0; i < tf_.db.size(); ++i) out.fine.residual_db[i] = tf_.live[i] ? tf_.db[i] - out.rendered.db[i] : 0.0;
    summarise_fine(out.fine);
    out.fine.bells = bells;
    const CriteriaResult fine = evaluate_fine(out.fine, opt_.tolerance_db);
    for (const auto& f : fine.failures) out.criteria.failures.push_back(f);
    out.criteria.met = out.criteria.met && fine.met;
    out.valid = true;
    if (std::getenv("SONORA_GUITAR_REBUILD_TRACE"))
        std::fprintf(stderr, "  trace: sends %.1f/%.1f dB, %zu bells, %zu misses, loudness %+.2f LU, fine %.2f dB\n", x[0], x[1], bells.size(),
                     out.criteria.failures.size(), out.measure.lufs - cur_.lufs, out.fine.max_smoothed_db);
    return true;
}

// Bells for the next round: what the chain now does plus what is still missing,
// the power-weighted mean removed so the fit does not change the loudness.
Bells Solver::refit(const Bells& bells, const Round& at) const {
    const std::size_t n = tf_.db.size();
    std::vector<double> desired(n);
    for (std::size_t i = 0; i < n; ++i) desired[i] = eq_curve_db(bells, tf_.hz[i]) + at.fine.residual_db[i];
    // Loudness-neutral on the guitar's own spectrum: below 150 Hz the EQ does
    // nothing, so the power-weighted mean power gain of the rest must be one. What the
    // layers add is the sends' to cancel, not the EQ's.
    double wsum = 0.0, mean = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (tf_.hz[i] < kFineCorrectLowHz) continue;
        // db is the mean power per FFT line; a band holds a number of lines proportional to its frequency.
        const double w = std::pow(10.0, cf_.db[i] / 10.0) * tf_.hz[i];
        wsum += w;
        mean += w * std::pow(10.0, desired[i] / 10.0);
    }
    // Power-neutral, not dB-mean-neutral: swings up and down add power (Jensen).
    mean = (wsum > 0.0 && mean > 0.0) ? 10.0 * std::log10(mean / wsum) : 0.0;
    for (std::size_t i = 0; i < n; ++i) desired[i] = tf_.hz[i] < kFineCorrectLowHz ? 0.0 : desired[i] - mean;
    return fit_fine_eq(desired, opt_.max_bells, std::min(kFineAimDb, 0.7 * opt_.tolerance_db), &tf_.live).bells;
}

bool better(const Round& a, const Round& b) {  // a better than b
    if (!b.valid) return true;
    if (a.criteria.failures.size() != b.criteria.failures.size()) return a.criteria.failures.size() < b.criteria.failures.size();
    return a.fine.max_smoothed_db < b.fine.max_smoothed_db;
}

bool Solver::run(SolveResult& res, bool& cancelled, std::string& error) {
    Vec x = seed();
    Bells bells;
    Round best, cur;
    int rounds = 0;
    for (int round = 0; round < std::max(1, opt_.rounds); ++round) {
        if (!descend(bells, x, cancelled, error)) return false;
        if (cancelled) return true;
        // Judge the sends with the EQ as it is, then the EQ refit on that.
        Round before;
        if (!judge(bells, x, before, error)) return false;
        ++rounds;
        if (better(before, best)) best = before;
        if (before.criteria.met) break;
        bells = refit(bells, before);
        if (!judge(bells, x, cur, error)) return false;
        if (better(cur, best)) best = cur;
        if (cur.criteria.met) break;
        // More weight on what still misses.
        auto mentions = [&](const char* s) {
            return std::any_of(cur.criteria.failures.begin(), cur.criteria.failures.end(),
                               [&](const std::string& m) { return m.find(s) != std::string::npos; });
        };
        if (mentions("fizz")) w_.fizz *= 2.0;
        if (mentions("loudness")) w_.loud *= 2.0;
        if (mentions("mud")) w_.mud *= 2.0;
        if (mentions("harsh")) w_.harsh *= 2.0;
        if (mentions("resonance")) w_.reson *= 2.0;
        if (mentions("mono")) w_.mono *= 2.0;
    }
    FineReport& f = res.fine;
    f.eq = best.fine;
    f.rendered = best.rendered;
    f.rounds_run = rounds;
    f.renders = renders_;
    res.criteria = best.criteria;
    api::RebuildProposal full = proposal_of(best.bells, best.x, shape_, true);
    res.proposal.layers = full.layers;
    // The contract holds kMaxRebuildEqBands bells: the largest, in frequency order.
    Bells top = best.bells;
    std::stable_sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return std::fabs(a.gain_db) > std::fabs(b.gain_db); });
    if (top.size() > api::kMaxRebuildEqBands) top.resize(api::kMaxRebuildEqBands);
    std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.freq_hz < b.freq_hz; });
    res.proposal.corrective_eq = top;
    res.proposal.predicted.measure = best.measure.m;
    res.proposal.predicted.loudness_delta_lu = best.measure.lufs - cur_.lufs;
    res.proposal.predicted.low_mono_correlation = best.measure.low_mono_correlation;
    auto note = [&](const std::string& s) {
        if (res.proposal.notes.size() < api::kMaxRebuildNotes) res.proposal.notes.push_back(s.substr(0, api::kMaxRebuildText));
    };
    if (best.bells.size() > api::kMaxRebuildEqBands) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "the fine EQ has %zu bells over %zu AS EQ inserts; this proposal holds the %zu largest (full list in the fine report)",
                      best.bells.size(), f.eq.inserts(), api::kMaxRebuildEqBands);
        note(buf);
    }
    for (const auto& s : res.criteria.failures) note(s);
    if (res.proposal.layers.size() < 2) note("a layer was not needed at this target and is left out");
    if (cur_.m.side_db[static_cast<std::size_t>(api::RebuildRegion::Presence)] <= -50.0) note("the guitar bus is mono: the presence layer has no width to add");
    return true;
}

}  // namespace

bool solve_rebuild(const StereoBuffer& guitar, const SignalMeasure& current, const FineCurve& current_fine,
                   const api::RebuildMeasure& target, const FineCurve& target_fine, const FineCurve& reference_fine,
                   const SolveOptions& opt, SolveResult& result, bool& cancelled, std::string& error) {
    cancelled = false;
    result.proposal.current = current.m;
    result.proposal.target = target;
    result.fine.current = current_fine;
    result.fine.target = target_fine;
    result.fine.reference = reference_fine;
    Solver s(guitar, current, current_fine, target, target_fine, opt);
    const bool ok = s.run(result, cancelled, error);
    result.fine.renders = s.renders();
    return ok;
}

}  // namespace sonora::analyze::guitar_rebuild
