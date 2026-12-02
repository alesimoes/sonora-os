// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_pieces.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace sonora::analyze::synctracks {

namespace {

Onset before_onset(const std::vector<Onset>& on, std::size_t o) {
    if (o > 0 && o < on.size()) return on[o - 1];
    Onset far;
    far.peak = far.start = far.end = -std::numeric_limits<double>::max() / 4.0;
    return far;
}

double head_time(const KitInput& in, std::size_t hit) {
    const std::size_t o = in.hits[hit].onset;
    return o < in.onsets.size() ? in.onsets[o].peak : in.hits[hit].at;
}

// Drops the moves of the hits that make up piece k (those whose head lies
// in it and that carry its shift). True when one was dropped.
bool drop_piece(const KitInput& in, KitPlan& plan, const std::vector<Piece>& pieces, std::size_t k, KitWhy why) {
    if (k >= pieces.size() || pieces[k].shift == 0) return false;
    const double from = pieces[k].start;
    const double to = k + 1 < pieces.size() ? pieces[k + 1].start : std::numeric_limits<double>::max();
    bool any = false;
    for (std::size_t i = 0; i < in.hits.size(); ++i) {
        const double t = head_time(in, i);
        if (t >= from && t < to && plan.shift[i] == pieces[k].shift) plan.shift[i] = 0, plan.why[i] = why, any = true;
    }
    return any;
}

// The side to blame for a failed join between pieces k-1 and k: the moved
// one; when both moved, the incoming one.
std::size_t blamed(const std::vector<Piece>& p, std::size_t k) { return p[k].shift != 0 ? k : k - 1; }

bool in_order(const std::vector<JoinPlan>& joins, const JoinPlan& j, std::int64_t prev_shift, std::int64_t shift) {
    const std::int64_t a0 = j.join.at - j.join.crossfade / 2;
    const std::int64_t seg = j.join.at - shift;
    const std::int64_t prev_seg = joins.empty() ? 0 : joins.back().join.at - prev_shift;
    const std::int64_t prev_end = joins.empty() ? std::numeric_limits<std::int64_t>::min()
                                                : joins.back().join.at - joins.back().join.crossfade / 2 +
                                                      joins.back().join.crossfade;
    return seg > prev_seg && a0 >= prev_end;
}

// plan_join's verdict for (onset, shift before, shift after): it reads only
// those and the audio, so a pass that starts over after a dropped move asks
// the same questions again for every join before it. Each join gates every
// mic; without the memo a live kit's 32nd-note runs (hundreds of drops, each
// a fresh pass over all joins) held the run for minutes (2026-12-02).
using JoinMemo = std::map<std::tuple<std::size_t, std::int64_t, std::int64_t>, std::pair<bool, JoinPlan>>;

bool memo_join(const Members& members, const KitInput& in, const KitSettings& s, std::size_t o, std::int64_t prev_shift,
               std::int64_t shift, JoinPlan& j, JoinMemo& memo) {
    const auto key = std::make_tuple(o, prev_shift, shift);
    const auto it = memo.find(key);
    if (it != memo.end()) return j = it->second.second, it->second.first;
    const bool ok = plan_join(members, s.rate, in.onsets[o], before_onset(in.onsets, o), prev_shift, shift, j, s.gate);
    memo.emplace(key, std::make_pair(ok, j));
    return ok;
}

// One planning pass; false (after dropping a move) when it must start over.
bool plan_pass(const Members& members, const KitInput& in, const KitSettings& s, KitPlan& plan, JoinMemo& memo) {
    plan.pieces = kit_pieces(in, plan);
    plan.joins.clear();
    const std::vector<Piece>& p = plan.pieces;
    const double min_piece = s.min_piece_ms * s.rate / 1000.0;
    for (std::size_t k = 1; k < p.size(); ++k) {
        const double next = k + 1 < p.size() ? p[k + 1].start : std::numeric_limits<double>::max();
        if (p[k].shift != 0 && next - p[k].start < min_piece) {
            drop_piece(in, plan, p, k, KitWhy::no_join);
            ++plan.figures.skipped_joins;
            return false;
        }
        const std::size_t o = p[k].onset;
        JoinPlan j;
        bool ok = o < in.onsets.size() && memo_join(members, in, s, o, p[k - 1].shift, p[k].shift, j, memo);
        ok = ok && in_order(plan.joins, j, p[k - 1].shift, p[k].shift);
        if (ok) {
            plan.joins.push_back(j);
            continue;
        }
        ++plan.figures.skipped_joins;
        drop_piece(in, plan, p, blamed(p, k), KitWhy::no_join);
        return false;
    }
    return true;
}

}  // namespace

std::vector<Piece> kit_pieces(const KitInput& in, const KitPlan& plan) {
    std::vector<Piece> out(1);
    std::int64_t cur = 0;
    for (std::size_t i = 0; i < in.hits.size(); ++i) {
        const std::int64_t d = i < plan.shift.size() ? plan.shift[i] : 0;
        if (d == cur) continue;
        Piece x;
        x.onset = in.hits[i].onset;
        x.start = head_time(in, i);
        x.shift = d;
        x.want = double(d);
        x.conf = 1.0;
        out.push_back(x);
        cur = d;
    }
    return out;
}

void kit_plan_joins(const Members& members, const KitInput& in, const KitSettings& s, KitPlan& plan) {
    plan.figures.skipped_joins = 0;
    // Each failed pass drops at least one move, so this ends within one pass a hit.
    JoinMemo memo;
    for (std::size_t guard = 0; guard <= in.hits.size() + 1; ++guard)
        if (plan_pass(members, in, s, plan, memo)) break;
    KitFigures& f = plan.figures;
    f.joins = int(plan.joins.size());
    f.worst_level_db = f.worst_jump = f.worst_kink = 0.0;
    for (const JoinPlan& j : plan.joins) {
        f.worst_level_db = std::max(f.worst_level_db, std::fabs(j.join.level_db));
        f.worst_jump = std::max(f.worst_jump, j.join.jump);
        f.worst_kink = std::max(f.worst_kink, j.kink);
    }
}

void kit_to_unit(const KitPlan& plan, SyncUnit& u) {
    u.segments.clear();
    u.joins.clear();
    const bool moves = std::any_of(plan.pieces.begin(), plan.pieces.end(), [](const Piece& p) { return p.shift != 0; });
    if (!moves || plan.joins.size() + 1 != plan.pieces.size()) {
        u.applied = false;
        u.reason = "drums: nothing to move";
        return;
    }
    u.applied = true;
    u.reason.clear();
    for (std::size_t k = 0; k < plan.pieces.size(); ++k) {
        SyncSegment seg;
        seg.start = k == 0 ? 0 : plan.joins[k - 1].join.at - plan.pieces[k].shift;
        seg.offset = plan.pieces[k].shift;
        seg.confidence = 1.0;
        seg.matches = k == 0 ? 0 : 1;
        u.segments.push_back(seg);
    }
    for (const JoinPlan& j : plan.joins) u.joins.push_back(j.join);
}

}  // namespace sonora::analyze::synctracks
