// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/matching.h"

#include <algorithm>
#include <cmath>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

struct Point {
    double at;
    double s;
};

std::vector<Point> strong_points(const std::vector<Onset>& v) {
    std::vector<Point> p;
    for (const Onset& o : v)
        if (o.strength >= kStrongOnset) p.push_back({o.peak, double(o.strength)});
    return p;
}

std::vector<Point> strong_points(const std::vector<Target>& v) {
    std::vector<Point> p;
    for (const Target& t : v)
        if (t.strength >= kStrongOnset) p.push_back({t.at, double(t.strength)});
    return p;
}

// C(l) on a regular lag grid, l_k = (k - K) * step: the correlation of two
// Gaussian-kernel onset envelopes, normalised so a perfect match gives 1.
std::vector<double> envelope_xcorr(const std::vector<Point>& u, const std::vector<Point>& r, double span,
                                   double step, double sigma) {
    const std::size_t K = std::size_t(std::ceil(span / step));
    std::vector<double> c(2 * K + 1, 0.0);
    if (u.empty() || r.empty()) return c;
    double eu = 0.0, er = 0.0;
    for (const Point& p : u) eu += p.s * p.s;
    const double lo = u.front().at - span - 4.0 * sigma, hi = u.back().at + span + 4.0 * sigma;
    for (const Point& p : r)
        if (p.at >= lo && p.at <= hi) er += p.s * p.s;
    if (!(eu > 0.0 && er > 0.0)) return c;
    const double reach = span + 4.0 * sigma;
    for (const Point& p : u) {
        auto it = std::lower_bound(r.begin(), r.end(), p.at - reach, [](const Point& q, double v) { return q.at < v; });
        for (; it != r.end() && it->at <= p.at + reach; ++it) {
            const double d = p.at - it->at;
            const double w = p.s * it->s;
            const std::int64_t k0 = std::int64_t(std::floor((d - 4.0 * sigma) / step)) + std::int64_t(K);
            const std::int64_t k1 = std::int64_t(std::ceil((d + 4.0 * sigma) / step)) + std::int64_t(K);
            for (std::int64_t k = std::max<std::int64_t>(0, k0); k <= std::min<std::int64_t>(std::int64_t(2 * K), k1); ++k) {
                const double z = (double(k - std::int64_t(K)) * step - d) / sigma;
                c[std::size_t(k)] += w * std::exp(-0.5 * z * z);
            }
        }
    }
    const double norm = std::sqrt(eu * er);
    for (double& v : c) v /= norm;
    return c;
}

double parabola(const std::vector<double>& c, std::size_t k) {
    if (k == 0 || k + 1 >= c.size()) return 0.0;
    const double a = c[k - 1], b = c[k], d = c[k + 1], den = a - 2.0 * b + d;
    return den < 0.0 ? std::clamp(0.5 * (a - d) / den, -0.5, 0.5) : 0.0;
}

// Median of up to four target intervals around position `i` (6.2).
double local_spacing(const std::vector<Point>& r, std::size_t i) {
    std::vector<double> iv;
    const std::size_t from = i >= 2 ? i - 2 : 0;
    for (std::size_t k = from; k + 1 < r.size() && iv.size() < 4; ++k) iv.push_back(r[k + 1].at - r[k].at);
    return iv.empty() ? 1e18 : median_of(iv);
}

struct Near {
    std::size_t best = SIZE_MAX, second = SIZE_MAX;
    double d1 = 0.0, d2 = 0.0;
};

template <class P>
Near nearest_two(const std::vector<P>& v, double at, double w) {
    Near n;
    auto it = std::lower_bound(v.begin(), v.end(), at - w, [](const P& q, double x) { return q.at < x; });
    for (; it != v.end() && it->at <= at + w; ++it) {
        const double d = std::fabs(it->at - at);
        const std::size_t k = std::size_t(it - v.begin());
        if (n.best == SIZE_MAX || d < n.d1) {
            n.second = n.best, n.d2 = n.d1;
            n.best = k, n.d1 = d;
        } else if (n.second == SIZE_MAX || d < n.d2) {
            n.second = k, n.d2 = d;
        }
    }
    return n;
}

}  // namespace

CoarseLag coarse_lag(const std::vector<Onset>& unit, const std::vector<Target>& target, double rate, double max_lag) {
    CoarseLag out;
    const auto u = strong_points(unit);
    const auto r = strong_points(target);
    const double step = ms_to_frames(rate, 0.5), sigma = ms_to_frames(rate, 4.0);
    const auto c = envelope_xcorr(u, r, 2.0 * max_lag, step, sigma);
    const std::int64_t K = std::int64_t(c.size() / 2);
    const auto lag_of = [&](std::size_t k) { return double(std::int64_t(k) - K) * step; };
    std::size_t k0 = std::size_t(K);
    for (std::size_t k = 0; k < c.size(); ++k)
        if (std::fabs(lag_of(k)) <= max_lag && c[k] > c[k0]) k0 = k;
    out.peak = c[k0];
    if (!(out.peak > 0.0)) return out;
    out.lag = lag_of(k0) + parabola(c, k0) * step;
    out.at_edge = std::fabs(out.lag) >= max_lag - ms_to_frames(rate, 5.0);
    // Ambiguity: a second local maximum more than 10 ms away within 0.85 of
    // the first. Only a separate peak counts, one the correlation dips
    // between (to 0.7 of it): the lumps of a jittered part's broad peak are
    // not two lags.
    for (std::size_t k = 1; k + 1 < c.size(); ++k) {
        if (std::fabs(lag_of(k)) > max_lag || std::fabs(lag_of(k) - lag_of(k0)) <= ms_to_frames(rate, 10.0)) continue;
        if (!(c[k] > c[k - 1] && c[k] >= c[k + 1]) || c[k] < 0.85 * out.peak) continue;
        double dip = c[k];
        for (std::size_t j = std::min(k, k0); j <= std::max(k, k0); ++j) dip = std::min(dip, c[j]);
        if (dip <= 0.7 * c[k]) out.ambiguous = true;
    }
    // Beyond the span: a peak clearly higher than anything inside (above it
    // by the same 0.85 margin) means the part is off by more than the span
    // as a whole; the in-span peak is then an alias of a repeating pattern.
    std::size_t kb = c.size();
    for (std::size_t k = 0; k < c.size(); ++k)
        if (std::fabs(lag_of(k)) > max_lag && c[k] * 0.85 > out.peak && (kb == c.size() || c[k] > c[kb])) kb = k;
    if (kb != c.size()) {
        out.beyond = true;
        out.beyond_lag = lag_of(kb);
    }
    if (out.ambiguous) out.lag = 0.0;
    return out;
}

double onset_similarity(const std::vector<Onset>& a, const std::vector<Onset>& b, double rate, double span) {
    const auto pa = strong_points(a), pb = strong_points(b);
    if (pa.size() < 8 || pb.size() < 8) return 0.0;
    const auto c = envelope_xcorr(pa, pb, span, ms_to_frames(rate, 0.25), ms_to_frames(rate, 1.0));
    double best = 0.0;
    for (double v : c) best = std::max(best, v);
    // envelope_xcorr normalises by the target's energy near the first
    // series only; make it symmetric for a pair.
    const auto d = envelope_xcorr(pb, pa, span, ms_to_frames(rate, 0.25), ms_to_frames(rate, 1.0));
    double best2 = 0.0;
    for (double v : d) best2 = std::max(best2, v);
    return std::min(best, best2);
}

namespace {

// Sparse targets (6.2, brought forward from v1.1): a note where the
// reference plays nothing (a syncopated sixteenth of the bass against a
// kit on eighths, S6) is paired with the sixteenth slot the reference's
// own neighbours imply, at half confidence. The slots come from the two
// strong targets around the note, whose gap must be a whole number of
// grid sixteenths within 10 %, so detector bias and local tempo are the
// reference's, not the fitted grid's. Mutual as for real targets: no other
// strong unit onset is nearer the slot.
bool sparse_match(const std::vector<Onset>& unit, const std::vector<double>& u_at, const std::vector<Point>& r,
                  std::size_t index, double c, double lag, const BeatGrid& grid, const MatchSettings& s, Match& m) {
    if (!(grid.period > 0.0) || r.size() < 2) return false;
    const double six = grid.period / 4.0;
    const auto it = std::lower_bound(r.begin(), r.end(), c, [](const Point& q, double v) { return q.at < v; });
    if (it == r.begin() || it == r.end()) return false;
    const double a = (it - 1)->at, b = it->at, gap = b - a;
    const double k = std::round(gap / six);
    if (k < 2.0 || k > 8.0 || std::fabs(gap / k - six) > 0.1 * six) return false;
    const double step = gap / k;
    const double j = std::round((c - a) / step);
    if (j < 1.0 || j > k - 1.0) return false;  // the slot is a real target's
    const double slot = a + j * step;
    const double w = std::min(s.max_lag, 0.45 * step);
    const double d1 = std::fabs(c - slot);
    if (d1 > w) return false;
    for (std::size_t q = 0; q < u_at.size(); ++q)
        if (std::fabs(u_at[q] - lag - slot) < d1 && std::fabs(u_at[q] - unit[index].peak) > 1e-9) return false;
    const double d2 = step - d1;  // the next slot on the other side
    const double amb = d1 <= 1e-9 ? 1.0 : std::clamp(d2 / d1 - 1.0, 0.0, 1.0);
    const Onset& o = unit[index];
    m = Match{};
    m.onset = index;
    m.at = o.peak;
    m.target = slot;
    m.delta = o.peak - slot;
    m.conf = 0.5 * std::min(double(o.strength), std::min(it[-1].s, it->s)) * amb;
    if (m.conf < 0.15) return false;
    const double sigma = std::max(1.0, double(o.sigma));
    m.weight = m.conf / (sigma * sigma);
    return true;
}

}  // namespace

std::vector<Match> match_unit(const std::vector<Onset>& unit, const std::vector<Target>& target, const CoarseLag& lag,
                              const BeatGrid& grid, const MatchSettings& s) {
    std::vector<Match> out;
    const auto r = strong_points(target);
    if (r.empty()) return out;
    struct UPoint {
        double at;
        std::size_t index;
    };
    std::vector<UPoint> u;
    for (std::size_t i = 0; i < unit.size(); ++i)
        if (unit[i].strength >= kStrongOnset) u.push_back({unit[i].peak, i});
    const double head_tol = ms_to_frames(s.rate, 20.0);
    const auto u_points = [](const std::vector<UPoint>& v) {
        std::vector<double> a;
        for (const UPoint& x : v) a.push_back(x.at);
        return a;
    };
    const std::vector<double> u_at = u_points(u);
    for (const UPoint& p : u) {
        const double c = p.at - lag.lag;
        const auto it = std::lower_bound(r.begin(), r.end(), c, [](const Point& q, double v) { return q.at < v; });
        const double w = std::min(s.max_lag, 0.45 * local_spacing(r, std::size_t(it - r.begin())));
        const Near n = nearest_two(r, c, w);
        if (n.best == SIZE_MAX) {
            Match m;
            if (sparse_match(unit, u_at, r, p.index, c, lag.lag, grid, s, m)) out.push_back(m);
            continue;
        }
        // Mutual: the target's nearest strong unit onset is this one.
        const Near back = nearest_two(u, r[n.best].at + lag.lag, w);
        if (back.best == SIZE_MAX || u[back.best].index != p.index) continue;
        const double amb = n.second == SIZE_MAX || n.d1 <= 1e-9 ? 1.0 : std::clamp(n.d2 / n.d1 - 1.0, 0.0, 1.0);
        const Onset& o = unit[p.index];
        Match m;
        m.onset = p.index;
        m.at = o.peak;
        m.target = r[n.best].at;
        m.delta = o.peak - m.target;
        m.conf = std::min(double(o.strength), r[n.best].s) * amb;
        if (m.conf < 0.15) continue;
        const std::size_t b = near_beat(grid.beats, m.target, head_tol);
        m.head = b < grid.beats.size();
        const double h = !m.head ? 1.0 : grid.downbeat[b] ? 3.0 : 2.0;
        const double sigma = std::max(1.0, double(o.sigma));
        m.weight = h * m.conf / (sigma * sigma);
        out.push_back(m);
    }
    return out;
}

UnitStats unit_stats(const std::vector<Match>& m, std::size_t unit_strong, std::size_t target_strong, bool keep_feel) {
    UnitStats st;
    if (m.empty()) return st;
    std::vector<double> d, w;
    for (const Match& x : m) d.push_back(x.delta), w.push_back(x.weight);
    st.bias = weighted_median(d, w);
    st.spread = 1.4826 * weighted_mad(d, w, st.bias);
    st.dev = weighted_mad(d, w, keep_feel ? st.bias : 0.0);
    const double base = double(std::max<std::size_t>(1, std::min(unit_strong, target_strong)));
    st.share = std::min(1.0, double(m.size()) / base);
    return st;
}

void wanted_shifts(std::vector<Match>& m, const UnitStats& st, const ShiftSettings& s) {
    for (Match& x : m) {
        const double e = x.delta - (s.keep_feel ? st.bias : 0.0);
        x.want = std::fabs(e) > s.tolerance ? -s.strength * e : 0.0;
    }
}

std::size_t strong_targets_in(const std::vector<Target>& t, double from, double to) {
    std::size_t n = 0;
    for (const Target& x : t) n += x.strength >= kStrongOnset && x.at >= from && x.at <= to;
    return n;
}

}  // namespace sonora::analyze::synctracks
