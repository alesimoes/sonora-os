// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/joins.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;

std::int64_t ms(double rate, double m) { return std::int64_t(std::llround(rate * m / 1000.0)); }

double at(const std::vector<float>& x, std::int64_t i) {
    return i >= 0 && i < std::int64_t(x.size()) ? double(x[std::size_t(i)]) : 0.0;
}

// The two sides on the final timeline: a(t) = x(t - dA), b(t) = x(t - dB).
struct Sides {
    const Members& m;
    std::int64_t dA, dB;
    double a(std::size_t k, std::int64_t t) const { return at(m[k], t - dA); }
    double b(std::size_t k, std::int64_t t) const { return at(m[k], t - dB); }
};

// Pooled prefix sums of a*b, a^2, b^2 over [from, to), so rho over any
// window is O(1) (7.3: the search is O(range), not O(range * window)).
struct Pooled {
    std::int64_t from = 0;
    std::vector<double> ab, aa, bb;
    Pooled(const Sides& s, std::int64_t f, std::int64_t to) : from(f) {
        const std::size_t n = std::size_t(std::max<std::int64_t>(0, to - f));
        ab.assign(n + 1, 0.0), aa.assign(n + 1, 0.0), bb.assign(n + 1, 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            double x = 0.0, y = 0.0, z = 0.0;
            for (std::size_t k = 0; k < s.m.size(); ++k) {
                const double a = s.a(k, f + std::int64_t(i)), b = s.b(k, f + std::int64_t(i));
                x += a * b, y += a * a, z += b * b;
            }
            ab[i + 1] = ab[i] + x, aa[i + 1] = aa[i] + y, bb[i + 1] = bb[i] + z;
        }
    }
    double rho(std::int64_t t0, std::int64_t t1) const {
        const std::int64_t n = std::int64_t(ab.size()) - 1;
        const std::size_t i0 = std::size_t(std::clamp<std::int64_t>(t0 - from, 0, n));
        const std::size_t i1 = std::size_t(std::clamp<std::int64_t>(t1 - from, 0, n));
        const double x = ab[i1] - ab[i0], y = aa[i1] - aa[i0], z = bb[i1] - bb[i0];
        if (y < 1e-12 && z < 1e-12) return 1.0;  // silence meets silence cleanly
        return x / std::sqrt(std::max(y * z, 1e-24));
    }
};

// Value and slope mismatch over [j - half, j + half], summed over members;
// slope weighted as at 100 Hz so the two terms are comparable.
double mismatch(const Sides& s, std::int64_t j, std::int64_t half, double rate) {
    const double k = rate / (2.0 * kPi * 100.0);
    double e = 0.0;
    for (std::size_t m = 0; m < s.m.size(); ++m)
        for (std::int64_t t = j - half; t <= j + half; ++t) {
            const double da = s.a(m, t) - s.b(m, t);
            const double ds = (s.a(m, t) - s.a(m, t - 1)) - (s.b(m, t) - s.b(m, t - 1));
            e += da * da + k * k * ds * ds;
        }
    return e;
}

struct Geometry {
    std::int64_t lo = 0, hi = 0, j_min = 0;
    // J for a fade of length L: [max(lo + L/2, j_min), hi - (L - L/2)].
    std::int64_t j_lo(std::int64_t L) const { return std::max(lo + L / 2, j_min); }
    std::int64_t j_hi(std::int64_t L) const { return hi - (L - L / 2); }
};

JoinPlan make(JoinCase c, std::int64_t j, std::int64_t L, SyncFade shape, double rho, std::int64_t dA, std::int64_t dB) {
    JoinPlan p;
    p.kase = c;
    p.rho = rho;
    p.join.at = j;
    p.join.left_offset = dA;
    p.join.right_offset = dB;
    p.join.crossfade = std::max<std::int64_t>(1, L);
    p.join.shape = shape;
    p.join.transient = c == JoinCase::transient;
    return p;
}

double rho_at(const Pooled& pool, std::int64_t j, std::int64_t L, double rate) {
    const std::int64_t w = std::max(L, ms(rate, 10.0));
    return pool.rho(j - w / 2, j - w / 2 + w);
}

bool transient_option(const Sides& s, const Pooled& pool, const Geometry& g, double rate, JoinPlan& out) {
    const std::int64_t L = std::min(g.hi - g.lo, ms(rate, 5.0));
    const std::int64_t late = g.j_hi(L);
    if (late < g.j_lo(L)) return false;
    std::int64_t best = late;
    double bv = mismatch(s, late, 0, rate);
    for (std::int64_t j = std::max(g.j_lo(L), late - ms(rate, 1.0)); j < late; ++j)
        if (const double v = mismatch(s, j, 0, rate); v < bv) bv = v, best = j;
    const double r = rho_at(pool, best, L, rate);
    out = make(JoinCase::transient, best, L, r >= 0.41 ? SyncFade::linear : SyncFade::equal_power, r, s.dA, s.dB);
    return true;
}

bool splice_option(const Sides& s, const Pooled& pool, const Geometry& g, double rate, JoinPlan& out) {
    const std::int64_t L = std::min(g.hi - g.lo, ms(rate, 4.0));
    const std::int64_t lo = g.j_lo(L), hi = g.j_hi(L);
    if (hi < lo) return false;
    const std::int64_t half = std::max<std::int64_t>(1, ms(rate, 0.75));
    std::int64_t best = hi;
    double bv = 1e300;
    for (std::int64_t j = hi; j >= lo; --j)  // ties go late, nearer the masking attack
        if (const double v = mismatch(s, j, half, rate); v < bv) bv = v, best = j;
    out = make(JoinCase::splice, best, L, SyncFade::linear, rho_at(pool, best, L, rate), s.dA, s.dB);
    return true;
}

std::vector<JoinPlan> phase_options(const Sides& s, const Pooled& pool, const Geometry& g, double rate) {
    std::vector<JoinPlan> v;
    for (double m : {80.0, 60.0, 40.0, 20.0}) {
        const std::int64_t L = ms(rate, m);
        const std::int64_t lo = g.j_lo(L), hi = g.j_hi(L);
        if (hi < lo) continue;
        std::int64_t best = hi;
        double br = -2.0;
        for (std::int64_t j = hi; j >= lo; --j)
            if (const double r = rho_at(pool, j, L, rate); r > br) br = r, best = j;
        if (br >= 0.7) v.push_back(make(JoinCase::in_phase, best, L, SyncFade::linear, br, s.dA, s.dB));
    }
    return v;
}

bool passes(const JoinPlan& p, const Gate& g) {
    return p.join.level_db <= g.level_db && p.join.jump <= g.jump && p.kink <= g.kink;
}

}  // namespace

const char* join_case_name(JoinCase c) {
    switch (c) {
    case JoinCase::transient: return "transient";
    case JoinCase::in_phase: return "in_phase";
    case JoinCase::splice: return "splice";
    }
    return "splice";
}

namespace {

// One placement of the incoming piece (dB fixed): the options of 7.3, the
// first measured, then one retry (7.6). False when nothing fits or passes;
// `out` then holds the first option, if any.
bool place(const Members& members, double rate, const Onset& o, const Onset& p, std::int64_t dA, std::int64_t dB,
           const Gate& gate, JoinPlan& out) {
    Geometry g;
    g.lo = std::int64_t(std::ceil(p.end + double(std::max(dA, dB)))) + ms(rate, 2.0);
    g.hi = std::int64_t(std::floor(o.start + double(std::min(dA, dB)))) - ms(rate, 1.0);
    g.j_min = std::int64_t(std::floor(o.start + double(std::min(dA, dB)))) - ms(rate, 30.0);
    if (g.hi - g.lo < ms(rate, 3.0)) return false;
    const Sides s{members, dA, dB};
    const Pooled pool(s, g.lo - ms(rate, 50.0), g.hi + ms(rate, 50.0));
    std::vector<JoinPlan> options;
    JoinPlan x;
    if (o.transient) {
        if (transient_option(s, pool, g, rate, x)) options.push_back(x);
        if (splice_option(s, pool, g, rate, x)) options.push_back(x);
    } else {
        options = phase_options(s, pool, g, rate);
        if (options.size() > 2) options.resize(2);
        if (options.size() < 2 && splice_option(s, pool, g, rate, x)) options.push_back(x);
    }
    for (std::size_t i = 0; i < options.size() && i < 2; ++i) {
        measure_join(members, rate, options[i]);
        options[i].passed = passes(options[i], gate);
        if (options[i].passed) {
            out = options[i];
            return true;
        }
    }
    if (!options.empty()) out = options.front();
    return false;
}

// The local period (7.4): the first autocorrelation peak, pooled over the
// members, of the 30 ms of source before the attack. 0 when none is found.
std::int64_t local_period(const Members& members, double rate, double onset_start) {
    const std::int64_t n = ms(rate, 30.0), t1 = std::int64_t(std::floor(onset_start)), t0 = t1 - n;
    const auto r = [&](std::int64_t lag) {
        double ab = 0.0, aa = 0.0;
        for (const auto& x : members)
            for (std::int64_t t = t0 + lag; t < t1; ++t) ab += at(x, t) * at(x, t - lag), aa += at(x, t) * at(x, t);
        return aa > 1e-12 ? ab / aa : 0.0;
    };
    bool crossed = false;
    std::int64_t best = 0;
    double bv = 0.0;
    for (std::int64_t lag = 1; lag < n * 2 / 3; ++lag) {
        const double v = r(lag);
        if (!crossed) {
            crossed = v < 0.0;
            continue;
        }
        if (v > bv) bv = v, best = lag;
        else if (best > 0 && v < bv - 0.2) break;
    }
    return bv > 0.3 ? best : 0;
}

// Phase slack (7.4, WSOLA's tolerance search, Verhelst and Roelands 1993):
// the incoming piece may move by eps, |eps| <= the cap, so that it meets the
// outgoing audio in phase on sustained material. eps is ranked by
// rho(J; dB + eps) - 0.15 * |eps| / cap at the latest feasible J, and the
// best few are placed and gated as any join; the attack moves with the
// piece, so its timing error is |eps|, which the caller bounds.
bool slack_search(const Members& members, double rate, const Onset& o, const Onset& p, std::int64_t dA, std::int64_t dB,
                  const Gate& gate, JoinPlan& out) {
    std::int64_t cap = std::int64_t(std::floor(gate.phase_slack));
    if (const std::int64_t period = local_period(members, rate, o.start); period > 0) cap = std::min(cap, period / 2 + 1);
    if (cap < 1) return false;
    struct Cand { double score; std::int64_t eps; };
    std::vector<Cand> c;
    for (std::int64_t eps = -cap; eps <= cap; ++eps) {
        if (eps == 0) continue;
        const std::int64_t b = dB + eps;
        const std::int64_t hi = std::int64_t(std::floor(o.start + double(std::min(dA, b)))) - ms(rate, 1.0);
        const std::int64_t L = ms(rate, 10.0);
        const Sides s{members, dA, b};
        const Pooled pool(s, hi - L, hi);
        c.push_back({pool.rho(hi - L, hi) - 0.15 * double(std::llabs(eps)) / double(cap), eps});
    }
    // The best few by score, tried smallest move first: a join that clears
    // the synthetic bar with less slack moves the attack less.
    std::sort(c.begin(), c.end(), [](const Cand& x, const Cand& y) { return x.score > y.score; });
    if (c.size() > 6) c.resize(6);
    std::sort(c.begin(), c.end(), [](const Cand& x, const Cand& y) { return std::llabs(x.eps) < std::llabs(y.eps); });
    bool found = false;
    for (const Cand& k : c) {
        JoinPlan x;
        if (!place(members, rate, o, p, dA, dB + k.eps, gate, x)) continue;
        if (!found || x.kink < out.kink) out = x, found = true;
        if (x.kink <= 0.75 * gate.kink) break;
    }
    return found;
}

}  // namespace

bool plan_join(const Members& members, double rate, const Onset& o, const Onset& p, std::int64_t dA, std::int64_t dB,
               JoinPlan& out, const Gate& gate) {
    if (members.empty()) return false;
    const bool placed = place(members, rate, o, p, dA, dB, gate, out);
    // A short fade (T or S) across a phase offset passes the gate with a
    // slope break the synthetic bar (3x, three quarters of the gate) still
    // hears; the slack is then tried too and the smaller kink kept. An
    // in-phase join needs no slack.
    if (placed && (out.kase == JoinCase::in_phase || out.kink <= 0.75 * gate.kink)) return true;
    JoinPlan moved;
    if (slack_search(members, rate, o, p, dA, dB, gate, moved) && (!placed || moved.kink < out.kink)) {
        out = moved;
        return true;
    }
    return placed;
}

void measure_join(const Members& members, double rate, JoinPlan& p) {
    SyncJoin& j = p.join;
    const std::int64_t L = std::max<std::int64_t>(1, j.crossfade);
    const std::int64_t a0 = j.at - j.crossfade / 2, a1 = a0 + L;
    const auto gain_b = [&](std::int64_t t) { return std::clamp(double(t - a0) / double(L), 0.0, 1.0); };
    double worst_level = 0.0, worst_jump = 0.0, worst_kink = 0.0;
    for (const auto& x : members) {
        const auto A = [&](std::int64_t t) { return at(x, t - j.left_offset); };
        const auto B = [&](std::int64_t t) { return at(x, t - j.right_offset); };
        const auto y = [&](std::int64_t t) {
            const double u = gain_b(t);
            if (j.shape == SyncFade::linear) return (1.0 - u) * A(t) + u * B(t);
            return std::cos(0.5 * kPi * u) * A(t) + std::sin(0.5 * kPi * u) * B(t);
        };
        // 20 ms windows: shorter ones read a bass cycle's phase as a level change.
        const std::int64_t w = std::max<std::int64_t>(4, ms(rate, 20.0)), hop = std::max<std::int64_t>(1, ms(rate, 5.0));
        for (std::int64_t t = a0 - w; t + w <= a1 + w; t += hop) {
            // The level expected of the two sides, interpolated sample by
            // sample: a window that reaches past the fade must not expect the
            // side that no longer plays there.
            double ey = 0.0, ex = 0.0;
            for (std::int64_t i = t; i < t + w; ++i) {
                const double u = gain_b(i);
                ey += y(i) * y(i), ex += (1.0 - u) * A(i) * A(i) + u * B(i) * B(i);
            }
            const double expect = std::sqrt(ex / double(w));
            if (expect < 1e-5) continue;
            worst_level = std::max(worst_level, std::fabs(20.0 * std::log10(std::max(std::sqrt(ey / double(w)), 1e-9) / expect)));
        }
        double sy = 0.0, sab = 0.0, ky = 0.0, kab = 0.0;
        for (std::int64_t t = a0 - ms(rate, 1.0); t <= a1 + ms(rate, 1.0); ++t) {
            sy = std::max(sy, std::fabs(y(t) - y(t - 1)));
            sab = std::max({sab, std::fabs(A(t) - A(t - 1)), std::fabs(B(t) - B(t - 1))});
            ky = std::max(ky, std::fabs(y(t) - 2.0 * y(t - 1) + y(t - 2)));
            kab = std::max({kab, std::fabs(A(t) - 2.0 * A(t - 1) + A(t - 2)), std::fabs(B(t) - 2.0 * B(t - 1) + B(t - 2))});
        }
        if (sab > 1e-6) worst_jump = std::max(worst_jump, sy / sab);
        if (kab > 1e-6) worst_kink = std::max(worst_kink, ky / kab);
    }
    j.level_db = worst_level;
    j.jump = worst_jump;
    p.kink = worst_kink;
}

}  // namespace sonora::analyze::synctracks
