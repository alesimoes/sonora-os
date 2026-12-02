// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/matching.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>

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

namespace {

// 6.2 "Peaks": C smoothed by a triangle of 5 flux hops (6.7 ms), so the
// ripples of a jittered part's one broad peak are not rival lags.
std::vector<double> smooth_triangle(const std::vector<double>& c, double step, double rate) {
    const int h = std::max(1, int(std::lround(ms_to_frames(rate, 3.35) / step)));
    std::vector<double> o(c.size(), 0.0);
    for (std::size_t k = 0; k < c.size(); ++k) {
        double sum = 0.0, wsum = 0.0;
        for (int j = -h; j <= h; ++j) {
            const std::int64_t i = std::int64_t(k) + j;
            if (i < 0 || i >= std::int64_t(c.size())) continue;
            const double w = double(h + 1 - std::abs(j));
            sum += w * c[std::size_t(i)], wsum += w;
        }
        o[k] = sum / wsum;
    }
    return o;
}

struct LagPeak {
    std::size_t k;
    double lag;  // frames, parabola-refined
    double c;    // smoothed correlation at the maximum
};

// Distinct peaks of the smoothed C: two maxima are separate only when they
// are at least 10 ms apart and C dips under 0.7 of the lower one between
// them; otherwise they are one peak, at the higher maximum.
std::vector<LagPeak> distinct_peaks(const std::vector<double>& cs, double step, double rate,
                                    const std::function<double(std::size_t)>& lag_of) {
    std::vector<std::size_t> maxima;
    for (std::size_t k = 1; k + 1 < cs.size(); ++k)
        if (cs[k] > cs[k - 1] && cs[k] >= cs[k + 1] && cs[k] > 0.0) maxima.push_back(k);
    std::sort(maxima.begin(), maxima.end(), [&](std::size_t a, std::size_t b) { return cs[a] > cs[b]; });
    const double apart = ms_to_frames(rate, 10.0);
    std::vector<LagPeak> peaks;
    for (std::size_t k : maxima) {
        bool distinct = true;
        for (const LagPeak& p : peaks) {
            double dip = cs[k];
            for (std::size_t j = std::min(k, p.k); j <= std::max(k, p.k); ++j) dip = std::min(dip, cs[j]);
            if (std::fabs(lag_of(k) - lag_of(p.k)) < apart || dip >= 0.7 * cs[k]) {
                distinct = false;
                break;
            }
        }
        if (distinct) peaks.push_back({k, lag_of(k) + parabola(cs, k) * step, cs[k]});
    }
    return peaks;
}

}  // namespace

CoarseLag coarse_lag(const std::vector<Onset>& unit, const std::vector<Target>& target, double rate, double max_lag) {
    CoarseLag out;
    const auto u = strong_points(unit);
    const auto r = strong_points(target);
    const double step = ms_to_frames(rate, 0.5), sigma = ms_to_frames(rate, 4.0);
    const auto c = envelope_xcorr(u, r, 2.0 * max_lag, step, sigma);
    const std::int64_t K = std::int64_t(c.size() / 2);
    const std::function<double(std::size_t)> lag_of = [&](std::size_t k) { return double(std::int64_t(k) - K) * step; };
    const auto cs = smooth_triangle(c, step, rate);
    const auto peaks = distinct_peaks(cs, step, rate, lag_of);
    // 6.2 "Which peak": evidence first (rules 1, 2), then the smallest move
    // among equal aliases inside the span (rules 3 to 5).
    const LagPeak* best_in = nullptr;
    const LagPeak* best_out = nullptr;
    for (const LagPeak& p : peaks) {  // sorted by C, highest first
        const bool inside = std::fabs(p.lag) <= max_lag;
        if (inside && !best_in) best_in = &p;
        if (!inside && !best_out) best_out = &p;
    }
    if (!best_in && !best_out) return out;
    if (!best_in || (best_out && best_in->c < 0.85 * best_out->c)) {
        out.beyond = true;
        out.beyond_lag = best_out->lag;
        out.peak = c[best_out->k];
        return out;
    }
    std::vector<const LagPeak*> cand;
    for (const LagPeak& p : peaks)
        if (std::fabs(p.lag) <= max_lag && p.c >= 0.85 * best_in->c) cand.push_back(&p);
    std::sort(cand.begin(), cand.end(), [](const LagPeak* a, const LagPeak* b) { return std::fabs(a->lag) < std::fabs(b->lag); });
    if (cand.size() > 1) {
        if (std::fabs(cand[1]->lag) >= 1.25 * std::fabs(cand[0]->lag)) {
            out.conf_factor = 0.75;
        } else {
            out.ambiguous = true;
            out.conf_factor = 0.5;
            out.peak = c[cand[0]->k];
            return out;  // l0 = 0
        }
    }
    out.lag = cand[0]->lag;
    out.peak = c[cand[0]->k];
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
    const double w = std::min(s.scan > 0.0 ? s.scan : s.max_lag, 0.45 * step);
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
    m.sigma = double(o.sigma);
    m.window = w;
    return true;
}

}  // namespace

std::size_t matchable_count(const std::vector<Onset>& unit, double) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < unit.size(); ++i) n += unit[i].strength >= kStrongOnset;
    return n;
}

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
        const double w = std::min(s.scan > 0.0 ? s.scan : s.max_lag, 0.45 * local_spacing(r, std::size_t(it - r.begin())));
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
        m.sigma = double(o.sigma);
        m.window = w;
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
    // Weighted RMS (6.3, since the I10 ruling), not a weighted median.
    const double c = keep_feel ? st.bias : 0.0;
    double sw = 0.0, se = 0.0;
    for (std::size_t i = 0; i < d.size(); ++i) sw += w[i], se += w[i] * (d[i] - c) * (d[i] - c);
    st.dev = sw > 0.0 ? std::sqrt(se / sw) : 0.0;
    const double base = double(std::max<std::size_t>(1, std::min(unit_strong, target_strong)));
    st.share = std::min(1.0, double(m.size()) / base);
    return st;
}

constexpr double kPi = 3.14159265358979323846;

void rhythm_test(const std::vector<Match>& m, double l0, UnitStats& st) {
    std::complex<double> acc;
    double sc = 0.0, sc2 = 0.0;
    for (const Match& x : m) {
        if (!(x.window > 0.0)) continue;
        const double z = kPi * std::clamp((x.delta - l0) / x.window, -1.0, 1.0);
        acc += x.conf * std::polar(1.0, z);
        sc += x.conf, sc2 += x.conf * x.conf;
    }
    st.rm = sc > 0.0 ? std::abs(acc) / sc : 0.0;
    st.n_eff = sc2 > 0.0 ? sc * sc / sc2 : 0.0;
}

bool follows_reference(const UnitStats& st) {
    if (!(st.n_eff > 0.0)) return false;
    return st.rm >= std::min(0.8, std::max(0.35, std::sqrt(10.0 / st.n_eff)));
}

void wanted_shifts(std::vector<Match>& m, const UnitStats& st, const ShiftSettings& s) {
    for (Match& x : m) {
        const double e = x.delta - (s.keep_feel ? st.bias : 0.0);
        // 6.4: 2 sigma keeps the pass from cutting on its own measurement noise.
        // No strength here: it scales each piece after the fit (6.4,
        // 54fa0e7e2), so strength never changes where the cuts fall.
        x.want = std::fabs(e) > std::max(s.tolerance, 2.0 * x.sigma) ? -e : 0.0;
        x.full = -e;
    }
}

std::size_t heads_unscanned(const std::vector<Onset>& unit, const std::vector<Target>& target, double lag, double scan) {
    const auto u = strong_points(unit);
    std::size_t n = 0;
    for (const Point& h : strong_points(target)) {
        const auto it = std::lower_bound(u.begin(), u.end(), h.at + lag - scan, [](const Point& q, double v) { return q.at < v; });
        n += it == u.end() || it->at > h.at + lag + scan;
    }
    return n;
}

std::size_t strong_targets_in(const std::vector<Target>& t, double from, double to) {
    std::size_t n = 0;
    for (const Target& x : t) n += x.strength >= kStrongOnset && x.at >= from && x.at <= to;
    return n;
}

}  // namespace sonora::analyze::synctracks
