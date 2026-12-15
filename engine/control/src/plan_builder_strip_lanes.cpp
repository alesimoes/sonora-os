// SPDX-License-Identifier: GPL-3.0-or-later
#include "plan_builder_strip_lanes.h"

#include "plan_builder_lanes.h"

namespace sonora::plan_lanes {

namespace {

std::string str(uint64_t v) { return std::to_string(v); }

// The strip's lane for `param` naming no send, or one that names `send`.
const model::AutomationLane* find(const model::AutomationLanes& lanes, model::AutomationParam param,
                                  model::Id send) {
    for (const auto& l : lanes) {
        if (l->param == param && l->send == send) return l.get();
    }
    return nullptr;
}

// A lane the audio thread may play: finite, and a mute lane 0 or 1. A
// broken one is left out, as a plugin lane with a NaN is, and the rest of
// the strip still plays.
bool plays(const model::AutomationLane* l) {
    if (l == nullptr || !finite_lane(*l)) return false;
    return l->param != model::AutomationParam::Mute || mute_lane_plays(*l);
}

void add(StripLanes& out, const StripLane& s) {
    if (!plays(s.lane)) return;
    out.lanes.push_back(s);
    out.points += s.lane->points.size();
    if (s.send) ++out.send_lanes;
}

void add_sends(StripLanes& out, const model::AutomationLanes& lanes,
               const std::vector<model::Send>& sends, uint32_t strip) {
    for (const model::Send& sd : sends) {
        StripLane s;
        s.send = true;
        s.strip = strip;
        s.slot = sd.slot;
        s.param = kSendLaneLevel;
        s.lane = find(lanes, model::AutomationParam::SendLevel, sd.id);
        add(out, s);
        s.param = kSendLanePan;
        s.lane = find(lanes, model::AutomationParam::SendPan, sd.id);
        add(out, s);
    }
}

}  // namespace

bool count_strip_lanes(const model::Snapshot& snapshot, const BuildLimits& limits,
                       StripLanes& out, std::string& error) {
    out = StripLanes{};
    const auto& tracks = snapshot.edit->tracks;
    const auto& buses = snapshot.edit->buses;
    for (std::size_t ti = 0; ti < tracks.size() && ti < limits.engine_tracks; ++ti) {
        if (tracks[ti]->kind != model::TrackKind::Audio) continue;
        add_sends(out, tracks[ti]->automation, tracks[ti]->sends, static_cast<uint32_t>(ti));
    }
    for (uint32_t b = 0; b < buses.size() && b < limits.max_buses; ++b) {
        const model::AutomationLanes& lanes = buses[b].automation;
        add(out, {false, b, kStripVolume, 0, find(lanes, model::AutomationParam::Volume, 0)});
        add(out, {false, b, kStripPan, 0, find(lanes, model::AutomationParam::Pan, 0)});
        add(out, {false, b, kStripMute, 0, find(lanes, model::AutomationParam::Mute, 0)});
        add_sends(out, lanes, buses[b].sends, limits.engine_tracks + b);
    }
    // The Master has a gain and no pan or mute (ADR-0027 §9).
    add(out, {false, limits.max_buses, kStripVolume, 0,
              find(snapshot.edit->master_automation, model::AutomationParam::Volume, 0)});
    const uint64_t max_sends =
        (uint64_t{limits.engine_tracks} + limits.max_buses) * kStripSendSlots * 2;
    if (out.send_lanes > max_sends) {
        error = "the plan needs " + str(out.send_lanes) + " send lanes; the session allows " +
                str(max_sends) + " (limit: send lanes)";
        return false;
    }
    return true;
}

void copy_strip_lanes(const model::Snapshot& snapshot, const BuildLimits& limits,
                      const StripLanes& found, PlaybackPlan& plan, uint32_t& at) {
    const auto& buses = snapshot.edit->buses;
    for (uint32_t b = 0; b < buses.size() && b < limits.max_buses && b < plan.strip_count; ++b) {
        plan.strips[b].key = buses[b].id;
    }
    if (plan.strip_count != 0) plan.strips[plan.strip_count - 1].key = model::kMasterOutput;
    uint32_t send_at = 0;
    for (const StripLane& s : found.lanes) {
        const uint32_t first = at;
        for (const model::AutomationPoint& p : s.lane->points) {
            plan.auto_points[at++] = PlanAutoPoint{p.at, p.value};
        }
        const auto count = static_cast<uint32_t>(s.lane->points.size());
        if (s.send) {
            PlanSendLane& l = plan.send_lanes[send_at++];
            l.strip = s.strip;
            l.slot = s.slot;
            l.param = s.param;
            l.first = first;
            l.count = count;
            continue;
        }
        if (s.strip >= plan.strip_count) continue;
        plan.strips[s.strip].first[s.param] = first;
        plan.strips[s.strip].count[s.param] = count;
    }
}

}  // namespace sonora::plan_lanes
