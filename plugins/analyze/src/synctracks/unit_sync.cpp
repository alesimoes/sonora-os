// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/unit_sync.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "synctracks/foreign.h"
#include "synctracks/simple_sync.h"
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

// A join of piece k is a case-S candidate (7.4 rule 1) when no attack
// follows it and its sides are not already in phase.
bool splice_join(const Members& audio, double rate, const std::vector<Onset>& on, std::size_t o, std::int64_t dA,
                 std::int64_t dB) {
    return o < on.size() && !on[o].transient && join_rho(audio, rate, on[o], before(on, o), dA, dB) < 0.7;
}

// eps_k of 7.4 for piece i: zero when the fit left it in place (rule 2);
// else one value for its case-S joins, the left against the neighbour's
// applied shift and the right against its wanted one (rule 4):
// maximise min rho - 0.15 * |eps| / cap_k over |eps| <= cap_k.
std::int64_t piece_slack(const Members& audio, const std::vector<Onset>& on, const UnitSettings& s,
                         const std::vector<Piece>& pieces, const std::vector<std::int64_t>& applied, std::size_t i,
                         double phase_slack) {
    const std::int64_t want = pieces[i].shift;
    if (want == 0 || phase_slack <= 0.0) return 0;
    const bool left = i > 0 && splice_join(audio, s.rate, on, pieces[i].onset, applied[i - 1], want);
    const bool right = i + 1 < pieces.size() && splice_join(audio, s.rate, on, pieces[i + 1].onset, want, pieces[i + 1].shift);
    if (!left && !right) return 0;
    const std::size_t at_onset = left ? pieces[i].onset : pieces[i + 1].onset;
    const std::int64_t cap = slack_cap(audio, s.rate, on[at_onset], phase_slack);
    if (cap < 1) return 0;
    // A step of cap/48 turns the phase of a 41 Hz note by under 2 degrees.
    const std::int64_t step = std::max<std::int64_t>(1, cap / 48);
    std::int64_t best = 0;
    double bv = -1e300;
    for (std::int64_t e = -(cap / step) * step; e <= cap; e += step) {
        double r = 1e300;
        if (left) r = std::min(r, join_rho(audio, s.rate, on[pieces[i].onset], before(on, pieces[i].onset), applied[i - 1], want + e));
        if (right)
            r = std::min(r, join_rho(audio, s.rate, on[pieces[i + 1].onset], before(on, pieces[i + 1].onset), want + e,
                                     pieces[i + 1].shift));
        const double v = r - 0.15 * double(std::llabs(e)) / double(cap);
        if (v > bv || (v == bv && std::llabs(e) < std::llabs(best))) bv = v, best = e;
    }
    return best;
}

// Plans the joins left to right. A join that leaves no room, fails the gate
// or would not keep the segments in order merges its two pieces (7.2, 7.6),
// and planning starts over: the merged piece's shift moved both its joins.
// Each piece takes its phase slack (7.4) before its left join is planned,
// so every join uses its left neighbour's applied shift. The applied shifts
// replace the wanted ones only once a pass completes, so a restart never
// compounds them; `slack` keeps eps_k per piece.
void plan_joins(const Members& audio, const std::vector<Onset>& on, const std::vector<Match>& m,
                const UnitSettings& s, std::vector<Piece>& pieces, std::vector<JoinPlan>& joins, int& skipped,
                std::vector<std::int64_t>& slack) {
    const double phase_slack = s.gate.phase_slack > 0.0 ? s.gate.phase_slack : 0.006 * s.rate;
    std::vector<std::int64_t> applied;
    for (bool again = true; again;) {
        again = false;
        joins.clear();
        applied.assign(pieces.size(), 0);
        for (std::size_t i = 0; i < pieces.size(); ++i) applied[i] = pieces[i].shift;
        for (std::size_t i = 0; i < pieces.size() && !again; ++i) {
            applied[i] = pieces[i].shift + piece_slack(audio, on, s, pieces, applied, i, phase_slack);
            if (i == 0) continue;
            const std::size_t o = pieces[i].onset;
            JoinPlan j;
            bool ok = o < on.size() && plan_join(audio, s.rate, on[o], before(on, o), applied[i - 1], applied[i], j, s.gate);
            if (ok) {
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
        }
    }
    slack.assign(pieces.size(), 0);
    for (std::size_t i = 0; i < pieces.size(); ++i) slack[i] = applied[i] - pieces[i].shift, pieces[i].shift = applied[i];
}

double unit_confidence(const UnitStats& st, const std::vector<Piece>& p, double lag_factor) {
    double w = 0.0, wc = 0.0;
    for (const Piece& x : p) w += x.weight, wc += x.weight * x.conf;
    const double mean = w > 0.0 ? wc / w : 0.0;
    return std::clamp(st.share * mean * lag_factor, 0.0, 1.0);
}

void after_stats(const std::vector<Match>& m, const std::vector<Piece>& p, const UnitStats& st, const UnitSettings& s,
                 UnitDiagnostics& d) {
    double sw = 0.0, sb = 0.0, sa = 0.0;
    const double centre = s.shift.keep_feel ? st.bias : 0.0;
    const double tol = effective_tolerance(s.fit);
    for (const Match& x : m) {
        const double r = x.delta + double(shift_at(p, x.at)) - centre;
        const double e = x.delta - centre;
        sw += x.weight, sb += x.weight * e * e, sa += x.weight * r * r;
        d.worst_before = std::max(d.worst_before, std::fabs(e));
        if (x.head) {
            ++d.heads;
            d.heads_aligned += std::fabs(r) <= tol;
        }
    }
    d.rms_before = sw > 0.0 ? std::sqrt(sb / sw) : 0.0;
    d.rms_after = sw > 0.0 ? std::sqrt(sa / sw) : 0.0;
    // 6.3 since the I10 ruling: dev is the weighted RMS, not a median that
    // only the piece heads reach (it read 0.00 in S6c).
    d.dev_after = d.rms_after;
}

void left_alone(SyncUnit& u, const std::string& why) {
    u.applied = false;
    u.reason = why;
    u.segments.clear();
    u.joins.clear();
}

void left_alone(SyncUnit& u, const std::string& why, const std::vector<Onset>& all, UnitDiagnostics& d) {
    d.onsets = all;
    d.foreign = foreign_count(all);
    left_alone(u, why);
}

void fill_applied(SyncUnit& u, const UnitDiagnostics& d) {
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

// Per head, the unit's strongest own onset within +-scan; the share of
// heads that have one comes back.
struct HeadCounts {
    std::size_t active = 0;   // heads with a note within a beat: the unit plays there
    std::size_t beyond = 0;   // active heads whose nearest note lies beyond the window
    std::size_t silent = 0;   // heads with no note at all within two beats
    std::size_t edge = 0;     // matched notes in the window's outer 10 %, not used
};

// Per head, the unit's strongest own onset within w = min(scan, 0.45 of
// the local head spacing) of head + lag (6.8's window). Only heads where
// the unit plays count (a guitar resting through a verse is not off the
// beat there). A note in the outer 10 % of w may be the next beat's: it is
// not used and its stretch keeps its piece's shift (owner, 2026-12-02).
// Returns matched over active heads.
double head_matches(const std::vector<Onset>& on, const std::vector<Target>& heads, double scan, double beat,
                    double lag, std::vector<Match>& m, HeadCounts& c) {
    m.clear();
    c = HeadCounts{};
    std::size_t matched = 0;
    for (std::size_t hi = 0; hi < heads.size(); ++hi) {
        const double at = heads[hi].at + lag;
        double spacing = 2.0 * beat;
        if (hi > 0) spacing = std::min(spacing, heads[hi].at - heads[hi - 1].at);
        if (hi + 1 < heads.size()) spacing = std::min(spacing, heads[hi + 1].at - heads[hi].at);
        const double w = std::min(scan, 0.45 * spacing);
        auto it = std::lower_bound(on.begin(), on.end(), at - 2.0 * beat, [](const Onset& o, double v) { return o.peak < v; });
        double nearest = std::numeric_limits<double>::infinity();
        std::size_t best = on.size();
        for (; it != on.end() && it->peak <= at + 2.0 * beat; ++it) {
            const double dd = std::fabs(it->peak - at);
            nearest = std::min(nearest, dd);
            if (dd <= w && (best == on.size() || it->strength > on[best].strength)) best = std::size_t(it - on.begin());
        }
        if (!std::isfinite(nearest)) {
            ++c.silent;
            continue;
        }
        if (nearest > beat) continue;
        ++c.active;
        if (best == on.size()) {
            ++c.beyond;
            continue;
        }
        ++matched;
        if (std::fabs(on[best].peak - at) > 0.9 * w) {
            ++c.edge;
            continue;
        }
        Match x;
        x.onset = best;
        x.at = on[best].peak;
        x.target = heads[hi].at;
        x.delta = x.at - x.target;
        x.conf = on[best].strength;
        x.sigma = std::max(1.0, double(on[best].sigma));
        x.weight = x.conf / (x.sigma * x.sigma);
        x.head = true;
        x.window = w;
        m.push_back(x);
    }
    return c.active ? double(matched) / double(c.active) : 0.0;
}

constexpr double kSimpleCover = 0.30;
constexpr double kLagHold = 0.25;    // the lag peak holds a quarter of the heads (owner's acceptance)

void simple_unit(const Members& audio, const Matched& x, const std::vector<Target>& heads, const BeatGrid& grid,
                 const UnitSettings& s, SyncUnit& u, UnitDiagnostics& d) {
    const double scan = s.scan > 0.0 ? s.scan : s.max_lag;
    const double beat = grid.period > 0.0 ? grid.period : 0.5 * s.rate;
    d.onsets = x.all;
    d.strong = strong_count(x.own);
    char b[320];
    // The design's coarse stage first: one rigid lag, the peak of the head
    // deltas within +-max_lag (the rhythm guitars sit ~42 ms off as a
    // whole); no peak holding a quarter of the heads: no lag.
    const LagPeak peak = constant_lag(x.own, heads, s.max_lag, s.rate);
    const double lag = peak.share >= kLagHold ? peak.lag : 0.0;
    HeadCounts hc;
    const double cover = head_matches(x.own, heads, scan, beat, lag, d.matches, hc);
    d.edge_skipped = int(hc.edge);
    d.beyond_window = int(hc.beyond);
    d.no_note = int(hc.silent);
    d.confidence = cover;
    u.confidence = cover;
    if (cover < kSimpleCover) {
        std::snprintf(b, sizeof b, "only %.0f %% of the beats it plays on have a note within +-%s ms: left alone", 100.0 * cover,
                      ms_text(scan, s.rate).c_str());
        return left_alone(u, b);
    }
    const double tol = effective_tolerance(s.fit);
    std::size_t in_time = 0;
    for (const Match& m : d.matches) in_time += std::fabs(m.delta) <= tol;
    if (d.matches.empty()) return left_alone(u, "already in time");
    for (Match& m : d.matches) m.want = m.full = -m.delta;
    d.stats = unit_stats(d.matches, matchable_count(x.own, s.rate), heads.size(), s.shift.keep_feel);
    UnitSettings sl = s;
    sl.fit.scan = scan;
    d.pieces = simple_pieces(d.matches, tol, s.fit.min_piece > 0.0 ? s.fit.min_piece : 0.75 * beat);
    // Within the tolerance a piece stays; the preset's strength scales the rest (6.4).
    for (Piece& p : d.pieces) p.shift = std::fabs(p.want) <= tol ? 0 : std::int64_t(std::llround(s.fit.strength * p.want));
    d.wanted_cuts = int(d.pieces.size()) - 1;
    plan_joins(audio, x.own, d.matches, sl, d.pieces, d.joins, d.skipped_joins, d.slack);
    after_stats(d.matches, d.pieces, d.stats, sl, d);
    const bool moves = std::any_of(d.pieces.begin(), d.pieces.end(), [](const Piece& p) { return p.shift != 0; });
    if (!moves) return left_alone(u, "already in time");
    fill_applied(u, d);
    const double act = double(std::max<std::size_t>(1, hc.active));
    std::snprintf(b, sizeof b,
                  "moved: constant lag %+.0f ms; %.0f %% already within %s ms; %zu at the window edge not used; "
                  "%.0f %% of the beats have their nearest note beyond +-%s ms; %zu beats with no note within 2 beats",
                  1000.0 * lag / s.rate, 100.0 * double(in_time) / double(d.matches.size()), ms_text(tol, s.rate).c_str(), hc.edge,
                  100.0 * double(hc.beyond) / act, ms_text(scan, s.rate).c_str(), hc.silent);
    u.reason = b;
}

}  // namespace

void sync_unit(const Members& audio, const std::vector<Onset>& all, const std::vector<Target>& targets,
               const BeatGrid& grid, const UnitSettings& s, SyncUnit& u, UnitDiagnostics& d) {
    u.onsets = int(all.size());
    // 4.2c: bleed and a note's decay bumps are ignored entirely from here on.
    Matched x;
    x.all = all;
    x.own = own_onsets(all, s.rate);
    d.strong = strong_count(x.own);
    if (s.simple) return simple_unit(audio, x, targets, grid, s, u, d);
    if (too_few(x.own, d.strong, grid)) return left_alone(u, "too few clear notes: left alone", x.all, d);
    x.lag = coarse_lag(x.own, targets, s.rate, s.max_lag);
    if (x.lag.beyond)
        return left_alone(u, "about " + ms_text(x.lag.beyond_lag, s.rate) +
                                 " ms off as a whole: move it by hand, then run again", x.all, d);
    x.m = match_unit(x.own, targets, x.lag, grid, MatchSettings{s.max_lag, s.rate, s.scan});
    d.spike = resolve_copies(audio, targets, grid, CopySettings{s.rate, s.max_lag, s.foreign_window, s.scan}, x);
    d.onsets = x.all;
    d.foreign = foreign_count(x.all);
    const std::vector<Onset>& onsets = x.own;
    d.strong = strong_count(onsets);
    d.lag = x.lag;
    d.matches = x.m;
    if (s.scan > 0.0) d.heads_unscanned = int(heads_unscanned(x.own, targets, d.lag.lag, s.scan));
    // 6.8: pieces move within +-scan of the whole-unit shift.
    UnitSettings sl = s;
    sl.fit.scan = s.scan;
    sl.fit.center = -d.lag.lag;
    if (d.lag.beyond)
        return left_alone(u, "about " + ms_text(d.lag.beyond_lag, s.rate) + " ms off as a whole: move it by hand, then run again");
    if (d.matches.empty()) return left_alone(u, "no onset matches the reference: left alone");
    const double from = d.matches.front().at - s.max_lag, to = d.matches.back().at + s.max_lag;
    d.stats = unit_stats(d.matches, matchable_count(onsets, s.rate), strong_targets_in(targets, from, to), s.shift.keep_feel);
    // 6.3 (54fa0e7e2): the closed-form rhythm test replaces the spread
    // veto, which a part paired only inside its windows could never trip.
    rhythm_test(d.matches, d.lag.lag, d.stats);
    if (!follows_reference(d.stats)) return left_alone(u, "does not follow the reference's rhythm: left alone");
    wanted_shifts(d.matches, d.stats, s.shift);
    d.pieces = fit_pieces(onsets, d.matches, grid, sl.fit);
    if (is_compressed_unit(x.all)) {
        // Guitar revision 3 (00.4): per phrase, a constant by consensus or
        // the cuts rule 3 admitted; neither anywhere leaves it alone (rule 4).
        std::vector<Piece> g;
        guitar_pieces(x.all, onsets, targets, d.matches, sl.fit, s.shift.keep_feel, d.pieces, g, d.guitar);
        d.pieces.swap(g);
        const bool moves = std::any_of(d.pieces.begin(), d.pieces.end(), [](const Piece& p) { return p.shift != 0; });
        if (!moves) return left_alone(u, d.guitar.reason.empty() ? "already in time" : d.guitar.reason);
    }
    d.wanted_cuts = int(d.pieces.size()) - 1;
    // 7.4's phase slack moves a piece up to 6 ms from its wanted shift; in a
    // compressed unit 00.7 (S12a a) promises every corrected piece within
    // 2 ms, so its slack is capped there (S12a measured -2.75 and -3.49 ms of
    // slack on two pieces, 2026-12-01).
    UnitSettings sj = sl;
    if (d.guitar.compressed) sj.gate.phase_slack = 0.002 * s.rate;
    plan_joins(audio, onsets, d.matches, sj, d.pieces, d.joins, d.skipped_joins, d.slack);
    after_stats(d.matches, d.pieces, d.stats, sl, d);
    d.confidence = unit_confidence(d.stats, d.pieces, d.lag.conf_factor);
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
    fill_applied(u, d);
}

}  // namespace sonora::analyze::synctracks
