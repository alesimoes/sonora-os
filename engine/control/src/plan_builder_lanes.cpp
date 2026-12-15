// SPDX-License-Identifier: GPL-3.0-or-later
#include "plan_builder_lanes.h"

#include <algorithm>
#include <cmath>

namespace sonora::plan_lanes {

namespace {

std::string str(uint64_t v) { return std::to_string(v); }

float lane_value(float v, const LaneTarget& t) { return std::min(std::max(v, t.min), t.max); }

// A lane on a stepped parameter (ADR-0027 §5, #250 review) holds each
// point's value until the next point's frame, then steps: auto_lane_value
// reads two points at one frame as a step, so a hold is one more point, at
// the next point's frame with the value before it. Interpolated, a ramp
// from choice 0 to 3 would walk the plugin through 1 and 2. Points that
// already form a step, or keep the value, need none.
bool needs_hold(const model::AutomationPoint& a, const model::AutomationPoint& b, const LaneTarget& t) {
    return t.stepped && b.at > a.at && lane_value(a.value, t) != lane_value(b.value, t);
}

std::size_t plan_points(const model::AutomationLane& l, const LaneTarget& t) {
    std::size_t n = l.points.size();
    for (std::size_t i = 1; i < l.points.size(); ++i) n += needs_hold(l.points[i - 1], l.points[i], t) ? 1 : 0;
    return n;
}

// Each track's volume (an offset on its fader, ADR-0373), pan and mute
// lanes (ADR-0027 §2, §10), copied whole: the plan stays one allocation
// the audio thread only reads. A mute lane holding anything but 0 or 1 is
// a broken document (the model refuses it), left out as a plugin lane with
// a NaN is.
const model::AutomationLane* lane_of(const model::TrackEdit& t, uint32_t k) {
    if (k == kAutoMute) {
        const model::AutomationLane* l = t.lane(model::AutomationParam::Mute);
        return l != nullptr && mute_lane_plays(*l) ? l : nullptr;
    }
    return t.lane(k == kAutoVolume ? model::AutomationParam::Volume
                                   : model::AutomationParam::Pan);
}

}  // namespace

bool mute_lane_plays(const model::AutomationLane& l) {
    return !l.points.empty() &&
           std::all_of(l.points.begin(), l.points.end(), [](const model::AutomationPoint& p) {
               return p.value == 0.0f || p.value == 1.0f;
           });
}

bool finite_lane(const model::AutomationLane& l) {
    return !l.points.empty() &&
           std::all_of(l.points.begin(), l.points.end(),
                       [](const model::AutomationPoint& p) { return std::isfinite(p.value); });
}

bool count_track_lanes(const Tracks& tracks, const std::vector<ChainBinding>& bindings,
                       const LaneResolver& lanes, const BuildLimits& limits, TrackLanes& out,
                       std::string& error) {
    out.points = 0;
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        for (uint32_t k = 0; k < kAutoParams; ++k) {
            if (const model::AutomationLane* l = lane_of(*tracks[ti], k)) {
                out.points += l->points.size();
            }
        }
    }
    // Plugin lanes (ADR-0027 §5). Only a chain whose node will name a store
    // takes changes; an unbound or silent one would never play its lanes.
    out.plugin.clear();
    out.first.assign(limits.engine_tracks, 0);
    out.count.assign(limits.engine_tracks, 0);
    for (std::size_t ti = 0; lanes && ti < tracks.size(); ++ti) {
        const ChainBinding& b = bindings[ti];
        const bool bound = b.active && b.channel_slot != kNoChannelSlot &&
                           b.channel_slot != kSilentChannelSlot && b.node_state != kNoNodeState &&
                           b.param_store != kNoParamStore;
        if (!bound) continue;
        out.first[ti] = static_cast<uint32_t>(out.plugin.size());
        for (const auto& lp : tracks[ti]->automation) {
            if (lp->param != model::AutomationParam::Plugin || lp->points.empty()) continue;
            // The model refuses non-finite values, so one here is a broken
            // document. A NaN passes the clamp below unchanged and would
            // reach the host as a parameter value: the lane is left out, as
            // a key that resolves to nothing is, and the rest still plays.
            const bool finite = std::all_of(lp->points.begin(), lp->points.end(),
                                            [](const model::AutomationPoint& p) {
                                                return std::isfinite(p.value);
                                            });
            if (!finite) continue;
            LaneTarget target;
            if (!lanes(*tracks[ti], lp->insert, lp->key, target)) continue;
            out.plugin.push_back(PluginLane{target, lp.get()});
            out.points += plan_points(*lp, target);
        }
        out.count[ti] = static_cast<uint32_t>(out.plugin.size()) - out.first[ti];
    }
    if (out.plugin.size() > limits.max_plugin_lanes) {
        error = "the plan needs " + str(out.plugin.size()) + " plugin lanes; the session allows " +
                str(limits.max_plugin_lanes) + " (limit: max_plugin_lanes)";
        return false;
    }
    return true;
}

void copy_track_lanes(const Tracks& tracks, const TrackLanes& found, PlaybackPlan& plan,
                      uint32_t& at) {
    for (std::size_t ti = 0; ti < tracks.size(); ++ti) {
        PlanTrack& pt = plan.tracks[ti];
        for (uint32_t k = 0; k < kAutoParams; ++k) {
            const model::AutomationLane* l = lane_of(*tracks[ti], k);
            if (l == nullptr) continue;
            pt.auto_first[k] = at;
            pt.auto_count[k] = static_cast<uint32_t>(l->points.size());
            for (const model::AutomationPoint& p : l->points) {
                plan.auto_points[at++] = PlanAutoPoint{p.at, p.value};
            }
        }
    }
    for (std::size_t li = 0; li < found.plugin.size(); ++li) {
        const PluginLane& pl = found.plugin[li];
        PlanPluginLane& lane = plan.plugin_lanes[li];
        lane.instance = pl.target.instance;
        lane.param = pl.target.param;
        lane.first = at;
        lane.count = static_cast<uint32_t>(plan_points(*pl.lane, pl.target));
        const auto& points = pl.lane->points;
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (i > 0 && needs_hold(points[i - 1], points[i], pl.target)) {
                plan.auto_points[at++] = PlanAutoPoint{points[i].at, lane_value(points[i - 1].value, pl.target)};
            }
            plan.auto_points[at++] = PlanAutoPoint{points[i].at, lane_value(points[i].value, pl.target)};
        }
    }
}

void bind_plugin_lanes(PlaybackPlan& plan, const TrackLanes& found, uint32_t engine_tracks) {
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        PlanNode& n = plan.nodes[ni];
        if (n.kind != NodeKind::InsertChain || n.strip != ChainStrip::Track ||
            n.param_store == kNoParamStore) {
            continue;
        }
        const uint32_t t = plan.tracks[n.track].engine_track;
        if (t >= engine_tracks) continue;
        n.first_plugin_lane = found.first[t];
        n.plugin_lane_count = found.count[t];
    }
}

}  // namespace sonora::plan_lanes
