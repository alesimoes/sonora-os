// SPDX-License-Identifier: GPL-3.0-or-later
//
// The lane edits that keep automation with the regions it rides (Automation
// Follows Edit): a move, a clear, Insert and Delete Time. Declared in
// automation_edit.h, with lane_value_at, which reads a lane the same way.
#include <algorithm>
#include <utility>

#include "automation_detail.h"
#include "automation_edit.h"

namespace sonora::ui {

using namespace model;
using automation_detail::aim;
using automation_detail::has_partner;

namespace {

// lane_value_at on a lane known to have a point.
float value_on(const std::vector<AutomationPoint>& pts, Frames at) {
    const auto next = std::upper_bound(pts.begin(), pts.end(), at,
                                       [](Frames f, const AutomationPoint& p) { return f < p.at; });
    if (next == pts.begin()) return pts.front().value;
    if (next == pts.end()) return pts.back().value;
    const AutomationPoint& a = *(next - 1);
    const AutomationPoint& b = *next;
    if (a.at == at) return a.value;
    const double t = static_cast<double>(at - a.at) / static_cast<double>(b.at - a.at);
    // In double before the subtraction: a plugin lane is not clamped, and
    // two finite floats far enough apart differ by more than a float holds,
    // which drew the whole segment at infinity.
    const double from = a.value;
    return static_cast<float>(from + t * (static_cast<double>(b.value) - from));
}

// Where the line arriving at `at` ends: the first of a step's two points,
// which lane_value_at passes over.
float value_before(const std::vector<AutomationPoint>& pts, Frames at) {
    const auto first = std::lower_bound(pts.begin(), pts.end(), at,
                                        [](const AutomationPoint& p, Frames f) { return p.at < f; });
    if (first != pts.end() && first->at == at) return first->value;
    return value_on(pts, at);
}

// A step whose two values agree is one point.
void push_point(std::vector<AutomationPoint>& out, AutomationPoint p) {
    if (!out.empty() && out.back().at == p.at && out.back().value == p.value) return;
    out.push_back(p);
}

// `pts` with [a, b] replaced by `inside` (sorted, within [a, b]) between a
// point at `a` holding the value arriving there and one at `b` holding the
// value leaving it, so nothing outside [a, b] plays differently.
std::vector<AutomationPoint> overlaid(const std::vector<AutomationPoint>& pts, Frames a, Frames b,
                                      const std::vector<AutomationPoint>& inside) {
    std::vector<AutomationPoint> out;
    for (const AutomationPoint& p : pts) {
        if (p.at < a) out.push_back(p);
    }
    push_point(out, {a, value_before(pts, a)});
    for (const AutomationPoint& p : inside) push_point(out, p);
    push_point(out, {b, value_on(pts, b)});
    for (const AutomationPoint& p : pts) {
        if (p.at > b) out.push_back(p);
    }
    return out;
}

bool flat(const AutomationLane& lane) {
    for (const AutomationPoint& p : lane.points) {
        if (p.value != lane.points.front().value) return false;
    }
    return true;
}

EditAutomation window_op(Id track, const AutomationLane& lane, Frames lo, Frames hi,
                         const std::vector<AutomationPoint>& pts) {
    EditAutomation op;
    op.track = track;
    aim(op, lane);
    op.from = lo;
    op.to = hi + 1;
    for (const AutomationPoint& p : pts) {
        if (p.at >= lo && p.at <= hi) op.points.push_back(p);
    }
    return op;
}

// `pts` without the points in [lo, hi] that play nothing: those holding
// the value the lane already holds on both sides, inside a flat run. Only
// flat runs, because they are found in one pass with no tolerance (a full
// lane must not cost Thin's quadratic worst case on a gesture), and a
// step's two points always stay.
std::vector<AutomationPoint> without_redundant(const std::vector<AutomationPoint>& pts, Frames lo,
                                               Frames hi) {
    std::vector<AutomationPoint> out;
    out.reserve(pts.size());
    for (std::size_t i = 0; i < pts.size(); ++i) {
        const AutomationPoint& p = pts[i];
        const bool flat_inside = p.at >= lo && p.at <= hi && !out.empty() &&
                                 i + 1 < pts.size() && !has_partner(pts, i) &&
                                 out.back().value == p.value && pts[i + 1].value == p.value;
        if (!flat_inside) out.push_back(p);
    }
    return out;
}

// The edit making `lane` into `after` over [lo, hi], appended to `out`. A
// lane the cap leaves no room in goes to `left_behind` instead: apply()
// would refuse its edit, and with it the region edit beside it.
void follow_lane(Id track, const AutomationLane& lane, Frames lo, Frames hi,
                 std::vector<AutomationPoint> after, std::vector<EditAutomation>& out,
                 std::vector<const AutomationLane*>* left_behind) {
    if (after.size() > kMaxAutomationPoints) after = without_redundant(after, lo, hi);
    if (after.size() > kMaxAutomationPoints) {
        if (left_behind != nullptr) left_behind->push_back(&lane);
        return;
    }
    out.push_back(window_op(track, lane, lo, hi, after));
}

}  // namespace

float lane_value_at(const AutomationLane* lane, Frames at, float fallback) {
    if (lane == nullptr || lane->points.empty()) return fallback;
    return value_on(lane->points, at);
}

std::vector<EditAutomation> follow_moves_ops(const TrackEdit& track, std::vector<LaneMove> moves,
                                             std::vector<const AutomationLane*>* left_behind) {
    std::vector<EditAutomation> out;
    moves.erase(std::remove_if(moves.begin(), moves.end(),
                               [](const LaneMove& m) {
                                   return m.to <= m.from || m.at == m.from || m.at < 0;
                               }),
                moves.end());
    if (moves.empty()) return out;
    std::sort(moves.begin(), moves.end(),
              [](const LaneMove& x, const LaneMove& y) { return x.from < y.from; });
    Frames lo = moves.front().from, hi = lo;
    for (const LaneMove& m : moves) {
        lo = std::min({lo, m.from, m.at});
        hi = std::max({hi, m.to, m.at + (m.to - m.from)});
    }
    // The op's range is [lo, hi + 1), which must stay a legal lane range.
    if (hi >= kMaxInteger - 1) return out;
    for (const auto& lane : track.automation) {
        if (lane == nullptr || lane->points.empty() || flat(*lane)) continue;
        const auto& pts = lane->points;
        std::vector<AutomationPoint> after = pts;
        // Every place left runs straight across first, butted clips as one
        // stretch; only then is each ride laid down, read from the lane as it
        // was.
        for (std::size_t i = 0; i < moves.size();) {
            const Frames from = moves[i].from;
            Frames to = moves[i].to;
            for (++i; i < moves.size() && moves[i].from <= to; ++i) to = std::max(to, moves[i].to);
            after = overlaid(after, from, to, {});
        }
        for (const LaneMove& m : moves) {
            const Frames end = m.at + (m.to - m.from);
            std::vector<AutomationPoint> carried{{m.at, value_on(pts, m.from)}};
            for (const AutomationPoint& p : pts) {
                if (p.at > m.from && p.at < m.to) carried.push_back({p.at - m.from + m.at, p.value});
            }
            carried.push_back({end, value_before(pts, m.to)});
            after = overlaid(after, m.at, end, carried);
        }
        follow_lane(track.id, *lane, lo, hi, std::move(after), out, left_behind);
    }
    return out;
}

std::vector<EditAutomation> follow_move_ops(const TrackEdit& track, Frames from, Frames to,
                                            Frames at,
                                            std::vector<const AutomationLane*>* left_behind) {
    return follow_moves_ops(track, {{from, to, at}}, left_behind);
}

std::vector<EditAutomation> follow_clear_ops(const TrackEdit& track, Frames from, Frames to,
                                             std::vector<const AutomationLane*>* left_behind) {
    std::vector<EditAutomation> out;
    if (to <= from || from < 0 || to >= kMaxInteger - 1) return out;
    for (const auto& lane : track.automation) {
        if (lane == nullptr || lane->points.empty() || flat(*lane)) continue;
        const auto& pts = lane->points;
        // No point in [from, to]: the lane already runs straight across.
        const bool inside = std::any_of(pts.begin(), pts.end(), [&](const AutomationPoint& p) {
            return p.at >= from && p.at <= to;
        });
        if (!inside) continue;
        follow_lane(track.id, *lane, from, to, overlaid(pts, from, to, {}), out, left_behind);
    }
    return out;
}

std::vector<EditAutomation> follow_time_ops(const TrackEdit& track, Frames at, Frames delta,
                                            std::vector<const AutomationLane*>* left_behind) {
    std::vector<EditAutomation> out;
    if (delta == 0 || at < 0 || at >= kMaxInteger - 1) return out;
    const Frames end = delta < 0 ? at - delta : at;   // where the surviving tail starts
    const Frames hi = kMaxInteger - 1;
    for (const auto& lane : track.automation) {
        if (lane == nullptr || lane->points.empty()) continue;
        const auto& pts = lane->points;
        // Nothing at or after `at`: the lane is held across the edit as it was.
        if (pts.back().at < at) continue;
        // The value the lane has going into `at` (the first of a step there)
        // and, for a delete, coming out of the removed stretch.
        const auto first = std::find_if(pts.begin(), pts.end(),
                                        [&](const AutomationPoint& p) { return p.at >= at; });
        const float v_in = first->at == at ? first->value : value_on(pts, at);
        std::vector<AutomationPoint> after;
        std::vector<AutomationPoint> moved;
        for (const AutomationPoint& p : pts) {
            if (p.at < end) continue;
            const Frames to = p.at + delta;
            if (to >= kMaxInteger - 1) continue;
            moved.push_back(AutomationPoint{to, p.value});
        }
        if (delta > 0) {
            after.push_back(AutomationPoint{at, v_in});
            // The stretch inserted holds the value it was cut at.
            if (moved.empty() || moved.front().at != at + delta) {
                after.push_back(AutomationPoint{at + delta, v_in});
            }
        } else {
            const float v_out = value_on(pts, end);
            const bool lands = !moved.empty() && moved.front().at == at;
            if (!lands) {
                after.push_back(AutomationPoint{at, v_in});
                if (v_out != v_in) after.push_back(AutomationPoint{at, v_out});
            }
        }
        for (const AutomationPoint& p : moved) after.push_back(p);
        follow_lane(track.id, *lane, at, hi, std::move(after), out, left_behind);
    }
    return out;
}

}  // namespace sonora::ui
