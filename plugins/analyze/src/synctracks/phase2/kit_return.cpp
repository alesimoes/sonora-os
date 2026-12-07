// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_return.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sonora::analyze::synctracks {

namespace {

constexpr double kReachSeconds = 0.005;

bool has_peak(const std::vector<double>& v, double t) { return std::find(v.begin(), v.end(), t) != v.end(); }

bool near_attack(const std::vector<double>& sorted, double t, double reach) {
    const auto it = std::lower_bound(sorted.begin(), sorted.end(), t - reach);
    return it != sorted.end() && *it <= t + reach;
}

std::int64_t offset_at(const SyncUnit& u, double source) {
    std::int64_t d = 0;
    for (const SyncSegment& s : u.segments)
        if (double(s.start) <= source) d = s.offset;
    return d;
}

std::size_t piece_at(const std::vector<Piece>& p, double t) {
    std::size_t k = 0;
    for (std::size_t i = 1; i < p.size(); ++i)
        if (p[i].start <= t) k = i;
    return k;
}

// The follower's real attacks: its own onsets and the flagged ones, which a
// join must neither cut into nor replay. Faint bleed guards nothing (4.2c).
std::vector<Onset> guards(const std::vector<Onset>& all, const std::vector<double>& copies) {
    std::vector<Onset> out;
    for (const Onset& o : all)
        if ((!o.foreign && !o.beating) || has_peak(copies, o.peak)) out.push_back(o);
    return out;
}

struct Planner {
    const Members& audio;
    const std::vector<Onset>& attacks;
    double rate;
    Gate gate;

    bool join(double at_peak, std::int64_t dA, std::int64_t dB, JoinPlan& out) const {
        const auto it = std::lower_bound(attacks.begin(), attacks.end(), at_peak,
                                         [](const Onset& o, double t) { return o.peak < t; });
        if (it == attacks.end() || it->peak != at_peak) return false;
        Onset before;
        before.peak = before.start = before.end = -std::numeric_limits<double>::max() / 4.0;
        if (it != attacks.begin()) before = *(it - 1);
        return plan_join(audio, rate, *it, before, dA, dB, out, gate);
    }
};

// Segments in order and no fade reaching into the next, as plan_joins asks.
bool ordered(const std::vector<Piece>& p, const std::vector<JoinPlan>& joins) {
    std::int64_t seg = 0, end = std::numeric_limits<std::int64_t>::min();
    for (std::size_t k = 0; k < joins.size(); ++k) {
        const SyncJoin& j = joins[k].join;
        const std::int64_t a0 = j.at - j.crossfade / 2, s = j.at - p[k + 1].shift;
        if (s <= seg || a0 < end) return false;
        seg = s, end = a0 + j.crossfade;
    }
    return true;
}

// Where the return is made: piece k, at the onset `onset` of `all`.
struct Return {
    std::size_t k, onset;
    double at;
    std::int64_t want;
};

// Piece k split there: [k as it was][back at `want`][the rest of k from its
// next matched note, if any]. False when a join cannot be made.
bool split_back(const Planner& plan, const std::vector<Match>& m, const Return& r, FollowerEdit edit) {
    const std::size_t k = r.k;
    const double at = r.at;
    const std::int64_t want = r.want;
    std::vector<Piece> p = edit.pieces;
    std::vector<JoinPlan> joins = edit.joins;
    std::vector<std::int64_t> slack = edit.slack;
    slack.resize(p.size(), 0);
    const Piece old = p[k];
    std::size_t next = old.m_lo;
    while (next < old.m_hi && next < m.size() && m[next].at <= at) ++next;
    const bool resumes = next < old.m_hi && next < m.size();
    Piece back = old;
    back.onset = r.onset;  // never SIZE_MAX: shift_at would not see the piece
    back.start = at;
    back.shift = want;
    back.want = double(want);
    back.weight = back.resid = 0.0;  // a return moves no note and counts none
    back.m_lo = back.m_hi = next;
    p[k].m_hi = next;
    JoinPlan j;
    if (!plan.join(at, old.shift, want, j)) return false;
    joins.insert(joins.begin() + std::ptrdiff_t(k), j);
    p.insert(p.begin() + std::ptrdiff_t(k) + 1, back);
    slack.insert(slack.begin() + std::ptrdiff_t(k) + 1, 0);
    std::size_t last = k + 1;  // the piece whose right-hand join is now stale
    if (resumes) {
        Piece again = old;
        again.onset = m[next].onset;
        again.start = m[next].at;
        again.m_lo = next;
        if (!plan.join(again.start, want, old.shift, j)) return false;
        joins.insert(joins.begin() + std::ptrdiff_t(last), j);
        p.insert(p.begin() + std::ptrdiff_t(last) + 1, again);
        slack.insert(slack.begin() + std::ptrdiff_t(last) + 1, edit.slack.size() > k ? edit.slack[k] : 0);
        ++last;
    } else if (last + 1 < p.size()) {
        if (p[last + 1].shift == want) {
            // The follower was coming back there anyway: one piece from here.
            Piece merged = p[last + 1];
            merged.start = at;
            merged.onset = back.onset;
            p[last] = merged;
            slack[last] = slack[last + 1];
            p.erase(p.begin() + std::ptrdiff_t(last) + 1);
            slack.erase(slack.begin() + std::ptrdiff_t(last) + 1);
            joins.erase(joins.begin() + std::ptrdiff_t(last));
        } else {
            if (!plan.join(p[last + 1].start, want, p[last + 1].shift, j)) return false;
            joins[last] = j;
        }
    }
    if (!ordered(p, joins)) return false;
    edit.pieces.swap(p);
    edit.joins.swap(joins);
    edit.slack.swap(slack);
    return true;
}

}  // namespace

std::vector<double> kit_still_attacks(const KitInput& in, const KitPlan& plan) {
    std::vector<double> out;
    if (plan.figures.hits_moved == 0) return out;
    for (const KitGesture& g : in.gestures) {
        const double t = in.onsets[g.first].peak;
        const bool still = std::all_of(g.hits.begin(), g.hits.end(), [&](std::size_t h) { return plan.shift[h] == 0; });
        if (still && shift_at(plan.pieces, t) == 0) out.push_back(t);
    }
    return out;
}

void kit_return_points(const Members& audio, const std::vector<Onset>& all, const std::vector<double>& copies,
                       const std::vector<Match>& matches, const KitReturns& returns, double rate, Gate gate,
                       FollowerEdit edit) {
    if (copies.empty() || returns.attacks.empty() || edit.pieces.empty() || !returns.control) return;
    gate.splice_ms = 5.0;
    gate.min_room_ms = 2.0;
    const std::vector<Onset> attacks = guards(all, copies);
    const Planner planner{audio, attacks, rate, gate};
    SyncUnit control;
    bool asked = false;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Onset& o = all[i];
        if (!has_peak(copies, o.peak) || !near_attack(returns.attacks, o.peak, kReachSeconds * rate)) continue;
        const std::size_t k = piece_at(edit.pieces, o.peak);
        if (edit.pieces[k].shift == 0) continue;  // not on a moved piece: it starts nothing
        if (!asked) control = returns.control(), asked = true;
        const std::int64_t want = offset_at(control, o.peak);
        if (want != edit.pieces[k].shift) split_back(planner, matches, Return{k, i, o.peak, want}, edit);
    }
}

}  // namespace sonora::analyze::synctracks
