// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_check.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace sonora::analyze::synctracks {

namespace {

double ms_frames(double ms, double rate) { return ms * rate / 1000.0; }

double after(const KitInput& in, const KitPlan& p, std::size_t i) { return in.hits[i].at + double(p.shift[i]); }

bool in_tolerance(const KitInput& in, const KitPlan& p, std::size_t i, double tol) {
    // One frame of slack: Minimal's edge move is rounded to a whole frame.
    return std::fabs(after(in, p, i) - in.hits[i].grid) <= tol + 1.0;
}

// Drops the moves of a pair: only the hits that moved can be blamed.
bool drop(KitPlan& p, std::size_t a, std::size_t b) {
    bool any = false;
    for (std::size_t h : {a, b})
        if (p.shift[h] != 0) p.shift[h] = 0, p.why[h] = KitWhy::dropped, any = true;
    return any;
}

// One pass over consecutive kicks and over nearby kick-snare pairs; true
// when a move was dropped.
bool check_once(const KitInput& in, const KitSettings& s, KitPlan& p, int& dropped) {
    const double tol = ms_frames(s.tolerance_ms, s.rate);
    std::size_t prev_kick = in.hits.size();
    for (std::size_t i = 0; i < in.hits.size(); ++i) {
        if (in.hits[i].role != KitRole::kick) continue;
        if (prev_kick < in.hits.size() && (p.shift[i] != 0 || p.shift[prev_kick] != 0)) {
            const KitHit& a = in.hits[prev_kick];
            const KitHit& b = in.hits[i];
            const double before_gap = b.at - a.at;
            const double after_gap = after(in, p, i) - after(in, p, prev_kick);
            // "Closer than before" read against the grid: a pair whose gap
            // shrinks towards its grid interval (the kick after a fixed
            // run-over) is being repaired, not crowded.
            const double grid_gap = b.grid - a.grid;
            const bool worse = std::fabs(after_gap - grid_gap) > std::fabs(before_gap - grid_gap);
            const bool closer = after_gap < before_gap && worse &&
                                !(in_tolerance(in, p, i, tol) && in_tolerance(in, p, prev_kick, tol));
            const bool was = kit_rushed(a.at, b.at, a.grid, b.grid, s.rate);
            const bool now = kit_rushed(after(in, p, prev_kick), after(in, p, i), a.grid, b.grid, s.rate);
            if ((closer || (now && !was)) && drop(p, prev_kick, i)) return ++dropped, true;
        }
        prev_kick = i;
    }
    // The hits are in time order (kit_input_from), so the snares within
    // 60 ms of a kick are a run of neighbours. Scanning every hit for every
    // kick made a pass O(N^2) and the check O(N^3): on the owner's live kit,
    // once its windows were usable (about 2,000 backbone hits), the run sat
    // for minutes here (2026-12-02). Same pairs, same order.
    const double near_frames = ms_frames(60.0, s.rate);
    std::size_t lo = 0;
    for (std::size_t i = 0; i < in.hits.size(); ++i) {
        if (in.hits[i].role != KitRole::kick) continue;
        while (lo < i && in.hits[lo].at < in.hits[i].at - near_frames) ++lo;
        for (std::size_t j = lo; j < in.hits.size() && in.hits[j].at <= in.hits[i].at + near_frames; ++j) {
            if (in.hits[j].role != KitRole::snare || std::fabs(in.hits[j].at - in.hits[i].at) > near_frames) continue;
            if (p.shift[i] == 0 && p.shift[j] == 0) continue;
            const KitHit& k = in.hits[i];
            const KitHit& sn = in.hits[j];
            const bool was = kit_on_snare(k.at, sn.at, k.grid, sn.grid, s.rate);
            const bool now = kit_on_snare(after(in, p, i), after(in, p, j), k.grid, sn.grid, s.rate);
            if (now && !was && drop(p, i, j)) return ++dropped, true;
        }
    }
    return false;
}

}  // namespace

bool kit_rushed(double t1, double t2, double g1, double g2, double rate) {
    const double gap = g2 - g1;
    if (!(gap > 0.0)) return false;
    return t2 - t1 < gap - std::max(ms_frames(15.0, rate), 0.12 * gap);
}

bool kit_on_snare(double kick, double snare, double g_kick, double g_snare, double rate) {
    const double d = std::fabs(kick - snare);
    const bool same = std::fabs(g_kick - g_snare) < 0.5;
    return same ? d > ms_frames(15.0, rate) : d < ms_frames(30.0, rate);
}

int kit_check_plan(const KitInput& in, const KitSettings& s, KitPlan& plan) {
    int dropped = 0;
    // Each pass drops at least one move, so the loop ends within one pass a hit.
    for (std::size_t guard = 0; guard <= in.hits.size(); ++guard)
        if (!check_once(in, s, plan, dropped)) break;
    return dropped;
}

}  // namespace sonora::analyze::synctracks
