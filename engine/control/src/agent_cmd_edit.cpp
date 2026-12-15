// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan slice E2b: the range edits of the Edit menu on named tracks
// (`tracks=trk:1,trk:2 from=<frame> to=<frame>`, or `at=<frame>`), and the
// automation lane commands, as the operations ui/qt sends for them. Each
// acts on the active playlist of each track; a region the range cuts is
// split at the range's edge first, so nothing outside the range changes.
#include <string>
#include <utility>
#include <vector>

#include "agent_cmd.h"
#include "sonora/model/automation_dip.h"

namespace sonora {

namespace {

struct Range {
    std::vector<const model::TrackEdit*> tracks;
    model::Frames from = 0;
    model::Frames to = 0;
};

bool range_of(const AgentCmdInput& in, Range& r, std::string& why) {
    if (!agent_cmd_tracks(in, r.tracks, why) || !in.args.frames("from", r.from, why) ||
        !in.args.frames("to", r.to, why)) {
        return false;
    }
    if (r.from >= r.to) {
        why = agent_cmd_refusal("from must be before to");
        return false;
    }
    return true;
}

// Every audio region inside [from, to) removed; one the range cuts split at
// the edge first and only its inside part removed. A split's right part
// takes `next`, so the ids follow the members in order.
void clear_range(const model::Playlist& p, model::Frames from, model::Frames to, model::Id& next,
                 std::vector<model::Operation>& ops) {
    for (const model::Region& r : p.regions) {
        if (r.end() <= from || r.position >= to) continue;
        model::Id inside = r.id;
        if (r.end() > to) {
            ops.emplace_back(model::SplitRegion{p.id, r.id, to, next++});
        }
        if (r.position < from) {
            inside = next++;
            ops.emplace_back(model::SplitRegion{p.id, r.id, from, inside});
        }
        ops.emplace_back(model::RemoveRegion{p.id, inside});
    }
}

bool clear(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    Range r;
    if (!range_of(in, r, why)) return false;
    model::Id next = in.staged.next_id;
    for (const model::TrackEdit* t : r.tracks) {
        if (const model::Playlist* p = agent_cmd_active_playlist(*t)) {
            clear_range(*p, r.from, r.to, next, out.ops);
        }
    }
    return true;
}

bool any_after(const model::Playlist& p, model::Frames at) {
    for (const model::Region& r : p.regions) {
        if (r.end() > at) return true;
    }
    return false;
}

// Regions only: the interface's Delete Time also closes up automation and
// markers, which the agent edits with automation.edit and marker.move.
bool delete_time(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    Range r;
    if (!range_of(in, r, why)) return false;
    model::Id next = in.staged.next_id;
    for (const model::TrackEdit* t : r.tracks) {
        const model::Playlist* p = agent_cmd_active_playlist(*t);
        if (p == nullptr) continue;
        const bool later = any_after(*p, r.to);
        clear_range(*p, r.from, r.to, next, out.ops);
        if (later) out.ops.emplace_back(model::ShiftRegions{p->id, r.to, r.from - r.to});
    }
    return true;
}

// A region across `at` is split there, so its right part moves with the rest.
void split_at(const model::Playlist& p, model::Frames at, model::Id& next,
              std::vector<model::Operation>& ops) {
    for (const model::Region& r : p.regions) {
        if (r.position < at && r.end() > at) ops.emplace_back(model::SplitRegion{p.id, r.id, at, next++});
    }
}

bool insert_time(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    Range r;
    if (!range_of(in, r, why)) return false;
    model::Id next = in.staged.next_id;
    for (const model::TrackEdit* t : r.tracks) {
        const model::Playlist* p = agent_cmd_active_playlist(*t);
        if (p == nullptr || !any_after(*p, r.from)) continue;
        split_at(*p, r.from, next, out.ops);
        out.ops.emplace_back(model::ShiftRegions{p->id, r.from, r.to - r.from});
    }
    return true;
}

// At `at`, or at both edges of from/to.
bool separate(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    std::vector<model::Frames> points;
    model::Frames f = 0;
    if (in.args.has("at")) {
        if (!in.args.frames("at", f, why)) return false;
        points.push_back(f);
    } else {
        Range r;
        if (!range_of(in, r, why)) return false;
        points = {r.to, r.from};   // the later first, so the earlier split keeps its region id
    }
    model::Id next = in.staged.next_id;
    for (const model::TrackEdit* t : tracks) {
        const model::Playlist* p = agent_cmd_active_playlist(*t);
        if (p == nullptr) continue;
        for (const model::Frames at : points) split_at(*p, at, next, out.ops);
    }
    return true;
}

bool trim_to(const AgentCmdInput& in, AgentStagedOps& out, std::string& why, model::Edge edge) {
    std::vector<const model::TrackEdit*> tracks;
    model::Frames at = 0;
    if (!agent_cmd_tracks(in, tracks, why) || !in.args.frames("at", at, why)) return false;
    for (const model::TrackEdit* t : tracks) {
        const model::Playlist* p = agent_cmd_active_playlist(*t);
        if (p == nullptr) continue;
        for (const model::Region& r : p->regions) {
            if (at <= r.position || at >= r.end()) continue;
            model::TrimRegion trim;
            trim.playlist = p->id;
            trim.region = r.id;
            trim.edge = edge;
            trim.to = at;
            out.ops.emplace_back(std::move(trim));
        }
    }
    return true;
}

bool trim_start(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return trim_to(in, out, why, model::Edge::Start);
}

bool trim_end(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return trim_to(in, out, why, model::Edge::End);
}

// --- automation (ADR-0372, ADR-0363) ---

// The catalogue's lane index (0 Volume, 1 Pan) or its name. Volume Trim is
// folded into Volume since protocol 124 and is refused.
bool lane_param(const AgentCmdInput& in, model::AutomationParam& out, std::string& why) {
    const std::string p = in.args.has("param") ? in.args.text("param") : "volume";
    if (p == "0" || p == "volume") out = model::AutomationParam::Volume;
    else if (p == "1" || p == "pan") out = model::AutomationParam::Pan;
    else if (p == "mute") out = model::AutomationParam::Mute;
    else {
        why = agent_cmd_refusal("param is volume, pan or mute; a plug-in or send lane is cleared "
                                "with automation.clear_track or automation.edit");
        return false;
    }
    return true;
}

model::EditAutomation cleared(model::Id track, const model::AutomationLane& lane,
                              model::Frames from, model::Frames to) {
    model::EditAutomation e;
    e.track = track;
    e.param = lane.param;
    e.from = from;
    e.to = to;
    e.insert = lane.insert;
    e.key = lane.key;
    e.send = lane.send;
    return e;
}

bool clear_lane(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    model::AutomationParam param = model::AutomationParam::Volume;
    if (!agent_cmd_track(in, t, why) || !lane_param(in, param, why)) return false;
    model::Frames from = 0, to = model::kMaxInteger;
    if ((in.args.has("from") || in.args.has("to")) &&
        (!in.args.frames("from", from, why) || !in.args.frames("to", to, why))) {
        return false;
    }
    if (const model::AutomationLane* lane = t->lane(param)) {
        out.ops.emplace_back(cleared(t->id, *lane, from, to));
    }
    return true;
}

bool clear_track(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    for (const auto& lane : t->automation) {
        out.ops.emplace_back(cleared(t->id, *lane, 0, model::kMaxInteger));
    }
    return true;
}

// ADR-0363 §1's planner. dip.repeat is the same dip with the arguments
// given again: the engine keeps no "last dip" for the agent.
bool dip(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    Range r;
    double db = 0.0;
    if (!range_of(in, r, why) || !in.args.number("db", db, why)) return false;
    model::DipRequest req;
    for (const model::TrackEdit* t : r.tracks) req.tracks.push_back(t->id);
    req.from = r.from;
    req.to = r.to;
    req.db = static_cast<float>(db);
    if (in.args.has("ramp_in") && !in.args.frames("ramp_in", req.ramp_in, why)) return false;
    if (in.args.has("ramp_out") && !in.args.frames("ramp_out", req.ramp_out, why)) return false;
    std::string problem = model::dip_request_refusal(req);
    const model::DipPlan plan =
        problem.empty() ? model::plan_automation_dip(in.staged, req) : model::DipPlan{};
    if (problem.empty()) problem = plan.refusal;
    if (!problem.empty()) {
        why = agent_cmd_refusal(problem);
        return false;
    }
    for (const model::Member& m : plan.compound.ops) out.ops.push_back(model::to_operation(m));
    return true;
}

}  // namespace

const std::vector<AgentCmdEntry>& agent_edit_cmds() {
    static const std::vector<AgentCmdEntry> table = {
        {"edit.clear", clear},
        {"edit.cut", clear},
        {"edit.delete_time", delete_time},
        {"edit.insert_time", insert_time},
        {"edit.separate_at_selection", separate},
        {"edit.trim_start_to_insertion", trim_start},
        {"edit.trim_end_to_insertion", trim_end},
        {"automation.clear_lane", clear_lane, "param"},
        {"automation.clear_track", clear_track},
        {"automation.dip", dip},
        {"automation.dip.repeat", dip},
    };
    return table;
}

}  // namespace sonora
