// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/simple_sync.h"

#include <algorithm>
#include <cmath>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kBinMs = 2.0;
constexpr double kHoldMs = 10.0;
constexpr std::size_t kMedianSpan = 9;

std::vector<double> strong_peaks(const std::vector<Onset>& own) {
    std::vector<double> t;
    for (const Onset& o : own)
        if (o.strength >= kStrongOnset) t.push_back(o.peak);
    return t;
}

double piece_level(const std::vector<Match>& m, std::size_t lo, std::size_t hi) {
    std::vector<double> d;
    for (std::size_t i = lo; i < hi; ++i) d.push_back(m[i].delta);
    return d.empty() ? 0.0 : median_of(d);
}

Piece make_piece(const std::vector<Match>& m, std::size_t lo, std::size_t hi, bool first) {
    Piece p;
    p.m_lo = lo, p.m_hi = hi;
    if (!first) p.onset = m[lo].onset, p.start = m[lo].at;
    p.want = -piece_level(m, lo, hi);
    p.shift = std::llround(p.want);
    p.weight = double(hi - lo);
    std::vector<double> r;
    for (std::size_t i = lo; i < hi; ++i) r.push_back(std::fabs(-m[i].delta - p.want));
    p.resid = r.empty() ? 0.0 : median_of(r);
    p.conf = 1.0;
    return p;
}

}  // namespace

LagPeak constant_lag(const std::vector<Onset>& own, const std::vector<Target>& heads, double reach, double rate) {
    LagPeak out;
    const std::vector<double> t = strong_peaks(own);
    const double bin = ms_to_frames(rate, kBinMs);
    const int half = int(std::ceil(reach / bin));
    std::vector<double> h(std::size_t(2 * half + 1), 0.0);
    std::vector<std::vector<double>> per_head;
    for (const Target& x : heads) {
        auto it = std::lower_bound(t.begin(), t.end(), x.at - reach);
        std::vector<double> d;
        for (; it != t.end() && *it <= x.at + reach; ++it) d.push_back(*it - x.at);
        for (double v : d) h[std::size_t(std::clamp(int(std::lround(v / bin)) + half, 0, 2 * half))] += 1.0;
        if (!d.empty()) per_head.push_back(std::move(d));
    }
    if (per_head.empty()) return out;
    std::size_t best = std::size_t(half);
    double best_v = -1.0;
    for (std::size_t i = 0; i < h.size(); ++i) {
        const double v = 2.0 * h[i] + (i > 0 ? h[i - 1] : 0.0) + (i + 1 < h.size() ? h[i + 1] : 0.0);
        if (v > best_v) best_v = v, best = i;
    }
    out.lag = (double(best) - half) * bin;
    const double hold = ms_to_frames(rate, kHoldMs);
    std::size_t held = 0;
    for (const auto& d : per_head)
        held += std::any_of(d.begin(), d.end(), [&](double v) { return std::fabs(v - out.lag) <= hold; });
    out.share = double(held) / double(per_head.size());
    return out;
}

std::vector<Piece> simple_pieces(const std::vector<Match>& m, double tol, double min_len) {
    std::vector<Piece> out;
    if (m.empty()) return out;
    std::vector<double> run(m.size());
    for (std::size_t i = 0; i < m.size(); ++i) {
        const std::size_t a = i >= kMedianSpan / 2 ? i - kMedianSpan / 2 : 0, b = std::min(m.size(), i + kMedianSpan / 2 + 1);
        std::vector<double> d;
        for (std::size_t k = a; k < b; ++k) d.push_back(m[k].delta);
        run[i] = median_of(d);
    }
    std::vector<std::size_t> cuts{0};
    double level = run[0];
    for (std::size_t i = 1; i < m.size(); ++i)
        if (std::fabs(run[i] - level) > 2.0 * tol && m[i].at - m[cuts.back()].at >= min_len) cuts.push_back(i), level = run[i];
    // A last piece shorter than L_min joins the one before it.
    if (cuts.size() > 1 && m.back().at - m[cuts.back()].at < min_len) cuts.pop_back();
    cuts.push_back(m.size());
    for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
        Piece p = make_piece(m, cuts[k], cuts[k + 1], out.empty());
        if (!out.empty() && std::fabs(double(p.shift - out.back().shift)) < tol) {
            const bool first = out.back().onset == SIZE_MAX;
            out.back() = make_piece(m, out.back().m_lo, cuts[k + 1], first);
            continue;
        }
        out.push_back(p);
    }
    return out;
}

}  // namespace sonora::analyze::synctracks
