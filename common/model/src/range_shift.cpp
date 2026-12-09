// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/range_shift.h"

#include <algorithm>

#include "range_plan_detail.h"

namespace sonora::model {

namespace {

// One region's part inside the range, as it will be once the edges are split.
struct Part {
    Id region = 0;
    Frames position = 0;
};

struct TrackParts {
    Id playlist = 0;
    std::vector<Part> parts;   // ascending position
};

std::string request_refusal(const RangeShiftRequest& q) {
    if (q.tracks.empty()) return "no track is selected";
    if (q.from >= q.to) return "the range is empty";
    if (q.from < 0) return "the range starts before the session start";
    if (q.delta == 0) return "the range would not move";
    return {};
}

// The splits the edges need on `p`, and the parts they leave inside.
TrackParts cut_edges(const Playlist& p, const RangeShiftRequest& q, Id& next,
                     std::vector<Member>& splits) {
    TrackParts out;
    out.playlist = p.id;
    for (const Region& r : p.regions) {
        if (r.end() <= q.from || r.position >= q.to) continue;
        Id inside = r.id;
        if (r.position < q.from) {
            inside = next++;
            splits.push_back(SplitRegion{p.id, r.id, q.from, inside});
        }
        if (r.end() > q.to) splits.push_back(SplitRegion{p.id, inside, q.to, next++});
        out.parts.push_back({inside, std::max(r.position, q.from)});
    }
    return out;
}

}  // namespace

RangeShiftPlan plan_range_shift(const Snapshot& s, const RangeShiftRequest& q, Id next_id) {
    RangeShiftPlan plan;
    plan.next_id = next_id;
    plan.refusal = request_refusal(q);
    if (!plan.refusal.empty()) return plan;

    Id next = next_id;
    std::vector<Member> splits;
    std::vector<TrackParts> tracks;
    for (const Id id : q.tracks) {
        const Playlist* p = nullptr;
        plan.refusal = range_detail::audio_playlist(s, id, p);
        if (!plan.refusal.empty()) return plan;
        tracks.push_back(cut_edges(*p, q, next, splits));
    }
    std::vector<Member> moves;
    for (TrackParts& t : tracks) {
        if (q.delta > 0) std::reverse(t.parts.begin(), t.parts.end());
        for (const Part& part : t.parts) {
            if (part.position + q.delta < 0) {
                plan.refusal = "a region would move before the session start";
                return plan;
            }
            moves.push_back(MoveRegion{t.playlist, part.region, part.position + q.delta, next++});
        }
    }
    if (moves.empty()) return plan;
    if (splits.size() + moves.size() > kMaxCompoundMembers) {
        plan.refusal = range_detail::too_many(splits.size() + moves.size());
        return plan;
    }
    plan.moved = moves.size();
    plan.compound.ops = std::move(splits);
    for (Member& m : moves) plan.compound.ops.push_back(std::move(m));
    plan.next_id = next;
    return plan;
}

}  // namespace sonora::model
