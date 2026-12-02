// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/fit.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

struct Candidate {
    std::size_t onset = SIZE_MAX;
    double at = 0.0;
    double gamma = 0.0;
    std::size_t idx = 0;  // first match at or after `at`
};

struct Prefix {
    std::vector<double> s0, s1, s2;
    explicit Prefix(const std::vector<Match>& m) : s0(m.size() + 1, 0.0), s1(m.size() + 1, 0.0), s2(m.size() + 1, 0.0) {
        for (std::size_t i = 0; i < m.size(); ++i) {
            s0[i + 1] = s0[i] + m[i].weight;
            s1[i + 1] = s1[i] + m[i].weight * m[i].want;
            s2[i + 1] = s2[i] + m[i].weight * m[i].want * m[i].want;
        }
    }
    // min over m of sum w (u - m)^2 on [a, b)
    double cost(std::size_t a, std::size_t b) const {
        const double w = s0[b] - s0[a];
        if (!(w > 0.0)) return 0.0;
        const double s = s1[b] - s1[a];
        return std::max(0.0, (s2[b] - s2[a]) - s * s / w);
    }
};

// A candidate needs room for a join with both shifts equal (7.2): 6 ms
// between the previous onset's end and its start.
std::vector<Candidate> candidates(const std::vector<Onset>& on, const std::vector<Match>& m, const BeatGrid& g,
                                  const FitSettings& s, double gamma) {
    std::vector<Candidate> c;
    const double room = ms_to_frames(s.rate, 6.0), beat_tol = ms_to_frames(s.rate, 20.0);
    for (std::size_t j = 0; j < on.size(); ++j) {
        if (on[j].strength < kStrongOnset || on[j].no_cut) continue;  // no_cut: guitar 00.4 rule 3
        if (j > 0 && on[j].start - on[j - 1].end < room) continue;
        Candidate k;
        k.onset = j;
        k.at = on[j].peak;
        const std::size_t b = near_beat(g.beats, k.at, beat_tol);
        const double beat = b >= g.beats.size() ? 1.0 : g.downbeat[b] ? 0.5 : 0.7;
        const double material = on[j].transient ? 1.0 : 2.0;
        k.gamma = gamma * beat * material;
        k.idx = std::size_t(std::lower_bound(m.begin(), m.end(), k.at, [](const Match& x, double v) { return x.at < v; }) -
                            m.begin());
        c.push_back(k);
    }
    return c;
}

// D_k, the piece's full shift: every fit and clean-up decision is taken on
// it, so strength moves no cut (6.4).
std::int64_t full(double want, const FitSettings& s) {
    double lo = -s.max_lag, hi = s.max_lag;
    if (s.scan > 0.0) lo = std::max(lo, s.center - s.scan), hi = std::min(hi, s.center + s.scan);
    if (lo > hi) lo = hi = std::clamp(s.center, -s.max_lag, s.max_lag);
    return std::llround(std::clamp(want, lo, hi));
}
std::int64_t scaled(double want, const FitSettings& s) { return std::llround(s.strength * double(full(want, s))); }

void settle(Piece& p, const std::vector<Match>& m, const FitSettings& s, double w_typ) {
    std::vector<double> u, w;
    for (std::size_t i = p.m_lo; i < p.m_hi; ++i) u.push_back(m[i].want), w.push_back(m[i].weight);
    p.weight = 0.0;
    for (double x : w) p.weight += x;
    p.want = u.empty() ? 0.0 : weighted_median(u, w);
    p.shift = scaled(p.want, s);
    p.resid = u.empty() ? 0.0 : weighted_mad(u, w, double(full(p.want, s)));
    const double tol = effective_tolerance(s);
    const double first = w_typ > 0.0 ? 1.0 - std::exp(-2.0 * p.weight / w_typ) : 0.0;
    p.conf = first * std::clamp(1.0 - p.resid / std::max(ms_to_frames(s.rate, 4.0), 2.0 * tol), 0.0, 1.0);
}

void join_two(std::vector<Piece>& p, std::size_t i) {
    p[i].m_hi = p[i + 1].m_hi;
    p.erase(p.begin() + std::ptrdiff_t(i + 1));
}

// Merge neighbours whose shifts differ by no more than the tolerance, the
// closest pair first, until none is left (6.6 clean-up). A merge that would
// leave one of its clear notes more than the tolerance from the merged
// shift is not made: chained merges carried a note 21.1 ms late on a
// -15.7 ms shift (S9, tolerance 5 ms, measured 2026-12-01). A clear note
// inside the tolerance counts too: left where it is it stays inside it,
// moved with a neighbour it ended 7.8 ms off (S9, 2026-12-01).
bool merge_keeps_tolerance(const Piece& p, const std::vector<Match>& m, const FitSettings& s, double tol) {
    for (std::size_t k = p.m_lo; k < p.m_hi; ++k)
        if (m[k].conf >= 0.5 && std::fabs(m[k].full - double(full(p.want, s))) > tol) return false;
    return true;
}

void clean_up(std::vector<Piece>& p, const std::vector<Match>& m, const FitSettings& s, double w_typ) {
    const double tol = effective_tolerance(s);
    std::vector<bool> refused(p.size(), false);  // pair (i, i + 1) tried and kept apart
    for (;;) {
        std::size_t best = p.size();
        double bd = 0.0;
        for (std::size_t i = 0; i + 1 < p.size(); ++i) {
            const double d = std::fabs(double(full(p[i].want, s) - full(p[i + 1].want, s)));
            if (!refused[i] && d <= tol && (best == p.size() || d < bd)) best = i, bd = d;
        }
        if (best == p.size()) return;
        Piece q = p[best];
        q.m_hi = p[best + 1].m_hi;
        settle(q, m, s, w_typ);
        if (!merge_keeps_tolerance(q, m, s, tol)) {
            refused[best] = true;
            continue;
        }
        join_two(p, best);
        p[best] = q;
        refused.erase(refused.begin() + std::ptrdiff_t(best));
        refused.assign(refused.size(), false);
    }
}

// Validation S9 (b), 54fa0e7e2: a clear note never ends beyond the
// tolerance. The squared cost lets a low-weight clear note (large sigma)
// ride in a neighbour's piece: one 2.4 ms early carried by a -5.4 ms shift
// ended 7.8 ms off (S9, measured 2026-12-01). Design 6.6 (822db682f): the
// piece is split at that note's onset (or just after it), the worst such note first, only
// when both parts keep L_min (an edge piece may be short, as in the fit)
// and the onset is a cut candidate (room for a join). It never overrides
// the minimum piece: dense notes share their piece.
std::size_t split_at(const Piece& p, double from, double to, const std::vector<Candidate>& cand,
                     const std::vector<Match>& m, const FitSettings& s, double tol) {
    std::vector<std::pair<double, std::size_t>> bad;  // (error, match)
    for (std::size_t k = p.m_lo; k < p.m_hi; ++k) {
        const double e = std::fabs(m[k].full - double(full(p.want, s)));
        if (m[k].conf >= 0.5 && e > tol) bad.push_back({e, k});
    }
    std::sort(bad.begin(), bad.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
    // At the note's onset (it heads the second part) or at the first
    // candidate after it (it ends the first part): either isolates it.
    const auto fits = [&](std::size_t c) {
        return cand[c].idx > p.m_lo && cand[c].idx < p.m_hi && cand[c].at - from >= s.min_piece &&
               to - cand[c].at >= s.min_piece;
    };
    for (const auto& b : bad) {
        std::size_t after = cand.size();
        for (std::size_t c = 0; c < cand.size(); ++c) {
            if (cand[c].idx == b.second && cand[c].at == m[b.second].at && fits(c)) return c;
            if (after == cand.size() && cand[c].idx == b.second + 1) after = c;
        }
        if (after < cand.size() && fits(after)) return after;
    }
    return cand.size();
}

void split_for_clear_notes(std::vector<Piece>& p, const std::vector<Candidate>& cand, const std::vector<Match>& m,
                           const FitSettings& s, double w_typ) {
    const double tol = effective_tolerance(s);
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (merge_keeps_tolerance(p[i], m, s, tol)) continue;
        const double from = p[i].onset == SIZE_MAX ? -std::numeric_limits<double>::infinity() : p[i].start;
        const double to = i + 1 < p.size() ? p[i + 1].start : std::numeric_limits<double>::infinity();
        const std::size_t best = split_at(p[i], from, to, cand, m, s, tol);
        if (best == cand.size()) continue;
        Piece q = p[i];
        q.onset = cand[best].onset;
        q.start = cand[best].at;
        q.m_lo = cand[best].idx;
        p[i].m_hi = cand[best].idx;
        settle(p[i], m, s, w_typ);
        settle(q, m, s, w_typ);
        p.insert(p.begin() + std::ptrdiff_t(i + 1), q);
        --i;  // the first part may still hold an offending note
    }
}

}  // namespace

double effective_tolerance(const FitSettings& s) { return std::max(s.tolerance, ms_to_frames(s.rate, 1.5)); }

double typical_weight(const std::vector<Match>& m) {
    std::vector<double> w;
    for (const Match& x : m) w.push_back(x.weight);
    return median_of(w);
}

std::vector<Piece> fit_pieces(const std::vector<Onset>& onsets, const std::vector<Match>& m, const BeatGrid& grid,
                              const FitSettings& s) {
    std::vector<Piece> out;
    const double w_typ = typical_weight(m);
    const double tol = effective_tolerance(s);
    const auto cand = candidates(onsets, m, grid, s, 0.5 * w_typ * tol * tol);
    const Prefix pre(m);
    // Node 0 is the span's start; nodes 1..n the candidates.
    const std::size_t n = cand.size();
    const auto idx = [&](std::size_t k) { return k == 0 ? std::size_t(0) : cand[k - 1].idx; };
    const auto at = [&](std::size_t k) { return k == 0 ? -std::numeric_limits<double>::infinity() : cand[k - 1].at; };
    const auto cut = [&](std::size_t k) { return k == 0 ? 0.0 : cand[k - 1].gamma; };
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<double> F(n + 1, inf);
    std::vector<std::size_t> from(n + 1, 0);
    F[0] = 0.0;
    for (std::size_t b = 1; b <= n; ++b) {
        // The span's first piece may be short: it is the span's edge.
        F[b] = pre.cost(0, idx(b));
        from[b] = 0;
        for (std::size_t a = 1; a < b && at(b) - at(a) >= s.min_piece; ++a) {
            const double v = F[a] + pre.cost(idx(a), idx(b)) + cut(a);
            if (v < F[b]) F[b] = v, from[b] = a;
        }
    }
    // The last piece ends at the span's end whatever its length.
    double best = inf;
    std::size_t last = 0;
    for (std::size_t a = 0; a <= n; ++a) {
        const double v = F[a] + pre.cost(idx(a), m.size()) + cut(a);
        if (v < best) best = v, last = a;
    }
    std::vector<std::size_t> nodes;
    for (std::size_t k = last; k != 0; k = from[k]) nodes.push_back(k);
    nodes.push_back(0);
    std::reverse(nodes.begin(), nodes.end());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        Piece p;
        const std::size_t k = nodes[i];
        p.onset = k == 0 ? SIZE_MAX : cand[k - 1].onset;
        p.start = k == 0 ? 0.0 : cand[k - 1].at;
        p.m_lo = idx(k);
        p.m_hi = i + 1 < nodes.size() ? idx(nodes[i + 1]) : m.size();
        settle(p, m, s, w_typ);
        out.push_back(p);
    }
    // A piece with too little evidence rides with its heavier neighbour and
    // its cut goes (6.6): one clear head is enough to stand.
    for (bool changed = true; changed && out.size() > 1;) {
        changed = false;
        for (std::size_t i = 0; i < out.size(); ++i) {
            if (out[i].weight >= 0.25 * w_typ) continue;
            // A clear match is evidence whatever its sigma: weights span 25x
            // across one part (1/sigma^2), so a clearly matched note with a
            // slow attack fell under the weight bar and its piece took the
            // neighbour's shift, opposite to its own (S17: a note 16.9 ms late
            // moved 17.7 ms later; measured 2026-12-01).
            bool clear = false;
            for (std::size_t k = out[i].m_lo; k < out[i].m_hi; ++k) clear = clear || m[k].conf >= 0.5;
            if (clear) continue;
            const bool left = i > 0 && (i + 1 >= out.size() || out[i - 1].weight >= out[i + 1].weight);
            const std::size_t keep = left ? i - 1 : i + 1;
            const double want = out[keep].want;
            join_two(out, left ? i - 1 : i);
            Piece& q = out[left ? i - 1 : i];
            settle(q, m, s, w_typ);
            q.want = want;
            q.shift = scaled(want, s);
            changed = true;
            break;
        }
    }
    clean_up(out, m, s, w_typ);
    split_for_clear_notes(out, cand, m, s, w_typ);
    return out;
}

void merge_pieces(std::vector<Piece>& p, std::size_t i, const std::vector<Match>& m, const FitSettings& s) {
    if (i + 1 >= p.size()) return;
    const double w_typ = typical_weight(m);
    join_two(p, i);
    settle(p[i], m, s, w_typ);
    clean_up(p, m, s, w_typ);
}

std::int64_t shift_at(const std::vector<Piece>& p, double at) {
    std::int64_t d = p.empty() ? 0 : p.front().shift;
    for (const Piece& x : p)
        if (x.onset != SIZE_MAX && x.start <= at) d = x.shift;
    return d;
}

}  // namespace sonora::analyze::synctracks
