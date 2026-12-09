// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/range_clip_gain.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "range_plan_detail.h"

namespace sonora::model {

namespace {

// The line's level at source frame `src`, as the engine plays it: linear in
// amplitude between points, held outside them, 0 dB with no line.
double line_db_at(const std::vector<GainPoint>& line, Frames src) {
    if (line.empty()) return 0.0;
    if (src <= line.front().at) return line.front().db;
    if (src >= line.back().at) return line.back().db;
    std::size_t hi = 1;
    while (line[hi].at <= src) ++hi;
    const GainPoint& a = line[hi - 1];
    const GainPoint& b = line[hi];
    const double ga = std::pow(10.0, a.db / 20.0), gb = std::pow(10.0, b.db / 20.0);
    const double x = static_cast<double>(src - a.at) / static_cast<double>(b.at - a.at);
    return 20.0 * std::log10(ga + x * (gb - ga));
}

// How much of the change a source frame takes: 1 inside, 0 past a cut edge,
// a straight ramp between. A side the range does not cut takes it whole, so
// the points beyond the region's played span keep the line's shape there.
struct Envelope {
    bool cut_left = false, cut_right = false;
    Frames a = 0, b = 0;          // the range in source frames, [a, b)
    Frames in = 0, out = 0;       // ramp lengths, already fitted

    double at(Frames f) const {
        double left = 1.0, right = 1.0;
        if (cut_left) {
            if (f < a) left = 0.0;
            else if (in > 0 && f < a + in) left = static_cast<double>(f - a) / static_cast<double>(in);
        }
        if (cut_right) {
            if (f >= b) right = 0.0;
            else if (out > 0 && f > b - out) right = static_cast<double>(b - f) / static_cast<double>(out);
        }
        return std::min(left, right);
    }
};

Envelope envelope_for(const Region& r, const RangeGainRequest& q) {
    Envelope e;
    e.cut_left = r.position < q.from;
    e.cut_right = r.end() > q.to;
    e.a = r.source_offset + (std::max(r.position, q.from) - r.position);
    e.b = r.source_offset + (std::min(r.end(), q.to) - r.position);
    e.in = e.cut_left ? q.ramp : 0;
    e.out = e.cut_right ? q.ramp : 0;
    const Frames room = e.b - e.a;
    if (e.in + e.out > room) {
        const Frames both = e.in + e.out;
        e.in = e.in * room / both;
        e.out = room - e.in;
    }
    return e;
}

// The cut region's new line: every old point and the edge points, each the
// old level plus its share of `offset`. False when it would hold too many.
bool cut_line(const Region& r, const Envelope& e, double offset, std::vector<GainPoint>& out,
              bool& clamped) {
    std::map<Frames, double> at;
    for (const GainPoint& p : r.gain_line) at[p.at] = 0.0;
    if (e.cut_left) {
        at[e.in > 0 ? e.a : e.a - 1] = 0.0;
        at[e.in > 0 ? e.a + e.in : e.a] = 0.0;
    }
    if (e.cut_right) {
        at[e.out > 0 ? e.b - e.out : e.b - 1] = 0.0;
        at[e.b] = 0.0;
    }
    if (at.size() > kMaxGainPoints) return false;
    out.clear();
    for (const auto& kv : at) {
        const double want = line_db_at(r.gain_line, kv.first) + offset * e.at(kv.first);
        const double db = std::clamp(want, double(kMinGainDb), double(kMaxGainDb));
        clamped = clamped || db != want;
        out.push_back(GainPoint{kv.first, static_cast<float>(db)});
    }
    return true;
}

std::string request_refusal(const RangeGainRequest& q) {
    if (q.tracks.empty()) return "no track is selected";
    if (q.from >= q.to) return "the range is empty";
    if (q.ramp < 0) return "a clip gain ramp cannot be negative";
    if (!std::isfinite(q.db)) return "the clip gain is not a number";
    return {};
}

}  // namespace

RangeGainPlan plan_range_clip_gain(const Snapshot& s, const RangeGainRequest& q) {
    RangeGainPlan plan;
    plan.refusal = request_refusal(q);
    if (!plan.refusal.empty()) return plan;
    std::vector<Member> ops;
    for (const Id id : q.tracks) {
        const Playlist* p = nullptr;
        plan.refusal = range_detail::audio_playlist(s, id, p);
        if (!plan.refusal.empty()) return plan;
        for (const Region& r : p->regions) {
            if (r.end() <= q.from || r.position >= q.to) continue;
            const double offset = q.absolute ? double(q.db) - r.gain_db : double(q.db);
            bool clamped = false;
            SetRegionGain op{p->id, r.id, r.gain_db, r.gain_line};
            if (r.position >= q.from && r.end() <= q.to) {
                const double want = r.gain_db + offset;
                const double db = std::clamp(want, double(kMinGainDb), double(kMaxGainDb));
                clamped = db != want;
                op.gain_db = static_cast<float>(db);
            } else if (!cut_line(r, envelope_for(r, q), offset, op.gain_line, clamped)) {
                plan.refusal = r.name + "'s gain line would pass " +
                               std::to_string(kMaxGainPoints) + " points";
                return plan;
            }
            if (clamped) ++plan.clamped;
            if (op.gain_db == r.gain_db && op.gain_line == r.gain_line) continue;
            ops.push_back(std::move(op));
        }
    }
    if (ops.size() > kMaxCompoundMembers) {
        plan.refusal = range_detail::too_many(ops.size());
        return plan;
    }
    plan.compound.ops = std::move(ops);
    return plan;
}

}  // namespace sonora::model
