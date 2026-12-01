// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/unit_sync.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

std::string ms_text(double frames, double rate) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f", std::fabs(1000.0 * frames / rate));
    return b;
}

bool too_few(const std::vector<Onset>& on, std::size_t strong, const BeatGrid& g) {
    if (strong < 8) return true;
    if (!(g.period > 0.0)) return false;
    double first = 0.0, last = 0.0;
    bool any = false;
    for (const Onset& o : on)
        if (o.strength >= kStrongOnset) {
            if (!any) first = o.peak;
            last = o.peak, any = true;
        }
    return double(strong) < 0.25 * (last - first) / g.period;  // under 1 per 4 beats
}

// The onset before `o` in the source, or one that ended long ago.
Onset before(const std::vector<Onset>& on, std::size_t o) {
    if (o > 0 && o < on.size()) return on[o - 1];
    Onset far;
    far.peak = far.start = far.end = -std::numeric_limits<double>::max() / 4.0;
    return far;
}

// Plans the joins left to right. A join that leaves no room, fails the gate
// or would not keep the segments in order merges its two pieces (7.2, 7.6),
// and planning starts over: the merged piece's shift moved both its joins.
// A join may move its incoming piece by the phase slack (7.4); each join then
// uses its left neighbour's applied shift, and the applied shifts replace the
// wanted ones only once a pass completes, so a restart never compounds them.
// The slack is bounded by the tolerance less 0.25 ms, so a moved attack stays
// inside it.
void plan_joins(const Members& audio, const std::vector<Onset>& on, const std::vector<Match>& m,
                const UnitSettings& s, std::vector<Piece>& pieces, std::vector<JoinPlan>& joins, int& skipped) {
    Gate gate = s.gate;
    gate.phase_slack = std::max(0.0, std::min(0.006 * s.rate, effective_tolerance(s.fit) - 0.00025 * s.rate));
    std::vector<std::int64_t> applied;
    for (bool again = true; again;) {
        again = false;
        joins.clear();
        applied.assign(pieces.size(), 0);
        for (std::size_t i = 0; i < pieces.size(); ++i) applied[i] = pieces[i].shift;
        for (std::size_t i = 1; i < pieces.size(); ++i) {
            const std::size_t o = pieces[i].onset;
            JoinPlan j;
            bool ok = o < on.size() && plan_join(audio, s.rate, on[o], before(on, o), applied[i - 1], pieces[i].shift, j, gate);
            if (ok) {
                applied[i] = j.join.right_offset;
                const std::int64_t a0 = j.join.at - j.join.crossfade / 2;
                const std::int64_t seg = j.join.at - applied[i];
                const std::int64_t prev_seg = joins.empty() ? 0 : joins.back().join.at - applied[i - 1];
                const std::int64_t prev_end = joins.empty() ? std::numeric_limits<std::int64_t>::min()
                                                            : joins.back().join.at - joins.back().join.crossfade / 2 +
                                                                  joins.back().join.crossfade;
                ok = seg > prev_seg && a0 >= prev_end;
            }
            if (ok) {
                joins.push_back(j);
                continue;
            }
            ++skipped;
            merge_pieces(pieces, i - 1, m, s.fit);
            again = true;
            break;
        }
    }
    for (std::size_t i = 0; i < pieces.size() && i < applied.size(); ++i) pieces[i].shift = applied[i];
}

double unit_confidence(const UnitStats& st, const std::vector<Piece>& p, bool ambiguous) {
    double w = 0.0, wc = 0.0;
    for (const Piece& x : p) w += x.weight, wc += x.weight * x.conf;
    const double mean = w > 0.0 ? wc / w : 0.0;
    return std::clamp(st.share * mean * (ambiguous ? 0.5 : 1.0), 0.0, 1.0);
}

void after_stats(const std::vector<Match>& m, const std::vector<Piece>& p, const UnitStats& st, const UnitSettings& s,
                 UnitDiagnostics& d) {
    std::vector<double> dev, w;
    double sw = 0.0, sb = 0.0, sa = 0.0;
    const double centre = s.shift.keep_feel ? st.bias : 0.0;
    const double tol = effective_tolerance(s.fit);
    for (const Match& x : m) {
        const double r = x.delta + double(shift_at(p, x.at)) - centre;
        const double e = x.delta - centre;
        sw += x.weight, sb += x.weight * e * e, sa += x.weight * r * r;
        d.worst_before = std::max(d.worst_before, std::fabs(e));
        dev.push_back(std::fabs(r));
        w.push_back(x.weight);
        if (x.head) {
            ++d.heads;
            d.heads_aligned += std::fabs(r) <= tol;
        }
    }
    d.dev_after = weighted_median(dev, w);
    d.rms_before = sw > 0.0 ? std::sqrt(sb / sw) : 0.0;
    d.rms_after = sw > 0.0 ? std::sqrt(sa / sw) : 0.0;
}

void left_alone(SyncUnit& u, const std::string& why) {
    u.applied = false;
    u.reason = why;
    u.segments.clear();
    u.joins.clear();
}

}  // namespace

void sync_unit(const Members& audio, const std::vector<Onset>& onsets, const std::vector<Target>& targets,
               const BeatGrid& grid, const UnitSettings& s, SyncUnit& u, UnitDiagnostics& d) {
    u.onsets = int(onsets.size());
    d.strong = strong_count(onsets);
    if (too_few(onsets, d.strong, grid)) return left_alone(u, "too few clear notes: left alone");
    d.lag = coarse_lag(onsets, targets, s.rate, s.max_lag);
    if (d.lag.beyond || d.lag.at_edge)
        return left_alone(u, "about " + ms_text(d.lag.beyond ? d.lag.beyond_lag : d.lag.lag, s.rate) +
                                 " ms off as a whole: move it by hand, then run again");
    MatchSettings ms{s.max_lag, s.rate};
    d.matches = match_unit(onsets, targets, d.lag, grid, ms);
    if (d.matches.empty()) return left_alone(u, "no onset matches the reference: left alone");
    const double from = d.matches.front().at - s.max_lag, to = d.matches.back().at + s.max_lag;
    d.stats = unit_stats(d.matches, d.strong, strong_targets_in(targets, from, to), s.shift.keep_feel);
    if (grid.period > 0.0 && d.stats.spread > 0.35 * grid.period / 4.0)
        return left_alone(u, "does not follow the reference's rhythm: left alone");
    wanted_shifts(d.matches, d.stats, s.shift);
    d.pieces = fit_pieces(onsets, d.matches, grid, s.fit);
    d.wanted_cuts = int(d.pieces.size()) - 1;
    plan_joins(audio, onsets, d.matches, s, d.pieces, d.joins, d.skipped_joins);
    after_stats(d.matches, d.pieces, d.stats, s, d);
    d.confidence = unit_confidence(d.stats, d.pieces, d.lag.ambiguous);
    u.confidence = d.confidence;
    const double tol = effective_tolerance(s.fit);
    // I10, measured on the weighted RMS rather than the median: a single
    // note 35 ms late among tight ones (S10) leaves the median untouched
    // and is still the job. Already in time: RMS under the tolerance and no
    // note beyond three times it.
    if (d.rms_before < tol && d.worst_before <= 3.0 * tol) return left_alone(u, "already in time");
    const bool improves = d.rms_after < 0.8 * d.rms_before;
    if (!improves && d.wanted_cuts > 0 && d.joins.empty() && d.skipped_joins > 0)
        return left_alone(u, "no clean place to cut: left alone");
    if (!improves) return left_alone(u, "already in time");
    if (d.confidence < kSyncMinConfidence) {
        char b[64];
        std::snprintf(b, sizeof b, "low confidence (%.2f): left alone", d.confidence);
        return left_alone(u, b);
    }
    u.applied = true;
    u.reason.clear();
    u.segments.clear();
    u.joins.clear();
    for (std::size_t k = 0; k < d.pieces.size(); ++k) {
        SyncSegment seg;
        seg.start = k == 0 ? 0 : d.joins[k - 1].join.at - d.pieces[k].shift;
        seg.offset = d.pieces[k].shift;
        seg.confidence = std::clamp(d.pieces[k].conf, 0.0, 1.0);
        seg.matches = int(d.pieces[k].m_hi - d.pieces[k].m_lo);
        u.segments.push_back(seg);
    }
    for (const JoinPlan& j : d.joins) u.joins.push_back(j.join);
}

}  // namespace sonora::analyze::synctracks
