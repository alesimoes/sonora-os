// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan slice E2b: the region and clip commands on regions the agent names
// (`regions=rgn:5,rgn:6`) or, where the interface acts on a range, on the
// regions a range covers on named tracks; as the operations ui/qt's clip
// commands send (session_model_commands_clip.cpp).
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "agent_cmd.h"
#include "sonora/model/range_clip_gain.h"

namespace sonora {

namespace {

struct Named {
    model::Id playlist = 0;
    const model::Region* region = nullptr;
};

bool named_regions(const AgentCmdInput& in, std::vector<Named>& out, std::string& why) {
    out.clear();
    std::vector<model::Id> ids;
    if (!in.args.has("regions")) {
        why = agent_cmd_refusal("name the regions: regions=rgn:5,rgn:6");
        return false;
    }
    if (!in.args.ids("regions", "rgn:", ids, why)) return false;
    for (const model::Id id : ids) {
        Named n;
        n.region = agent_cmd_find_region(in.staged, id, n.playlist);
        if (n.region == nullptr) {
            why = agent_cmd_refusal("there is no audio region rgn:" + std::to_string(id));
            return false;
        }
        out.push_back(n);
    }
    return true;
}

bool rename_regions(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    for (const Named& n : regions) {
        out.ops.emplace_back(model::SetRegionName{n.playlist, n.region->id, in.args.text("name")});
    }
    return true;
}

// 1 to kColours as the palette numbers them, or "track" to wear the
// track's colour again.
bool colour_regions(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    std::uint8_t colour = model::kTrackColour;
    if (in.args.text("colour") != "track") {
        double c = 0.0;
        if (!in.args.number("colour", c, why) || c < 1.0 || c > model::kColours ||
            c != static_cast<int>(c)) {
            why = agent_cmd_refusal("colour is 1 to " + std::to_string(model::kColours) +
                                    ", or track");
            return false;
        }
        colour = static_cast<std::uint8_t>(c - 1.0);
    }
    for (const Named& n : regions) {
        out.ops.emplace_back(model::SetRegionColour{n.playlist, n.region->id, colour});
    }
    return true;
}

// On named regions: the level set or moved, the gain line kept. On named
// tracks with from/to: the range planner (ADR-0363 §5), as a range gesture.
bool gain(const AgentCmdInput& in, AgentStagedOps& out, std::string& why, bool absolute,
          double sign) {
    double db = absolute ? 0.0 : 1.0;
    if ((absolute || in.args.has("db")) && !in.args.number("db", db, why)) return false;
    db *= sign;
    if (!in.args.has("regions")) {
        std::vector<const model::TrackEdit*> tracks;
        model::RangeGainRequest r;
        if (!agent_cmd_tracks(in, tracks, why) || !in.args.frames("from", r.from, why) ||
            !in.args.frames("to", r.to, why)) {
            return false;
        }
        for (const model::TrackEdit* t : tracks) r.tracks.push_back(t->id);
        r.db = static_cast<float>(db);
        r.absolute = absolute;
        const model::RangeGainPlan plan = model::plan_range_clip_gain(in.staged, r);
        if (!plan.refusal.empty()) {
            why = agent_cmd_refusal(plan.refusal);
            return false;
        }
        for (const model::Member& m : plan.compound.ops) out.ops.push_back(model::to_operation(m));
        return true;
    }
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    for (const Named& n : regions) {
        const double level = absolute ? db : n.region->gain_db + db;
        out.ops.emplace_back(model::SetRegionGain{n.playlist, n.region->id,
                                                  static_cast<float>(level), n.region->gain_line});
    }
    return true;
}

bool clip_gain(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return gain(in, out, why, true, 1.0);
}

bool clip_gain_up(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return gain(in, out, why, false, 1.0);
}

bool clip_gain_down(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return gain(in, out, why, false, -1.0);
}

bool clear_gain_line(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    for (const Named& n : regions) {
        if (n.region->gain_line.empty()) continue;
        out.ops.emplace_back(model::SetRegionGain{n.playlist, n.region->id, n.region->gain_db, {}});
    }
    return true;
}

// ADR-0052: the group takes the id of its first member, every member on
// one audio playlist.
bool group_clips(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    if (regions.size() < 2) {
        why = agent_cmd_refusal("a clip group needs two regions or more");
        return false;
    }
    model::SetClipGroup g;
    g.playlist = regions[0].playlist;
    g.group = regions[0].region->id;
    for (const Named& n : regions) {
        if (n.playlist != g.playlist) {
            why = agent_cmd_refusal("a clip group's regions are on one playlist");
            return false;
        }
        g.members.push_back({n.region->id, n.region->loop});
    }
    out.ops.emplace_back(std::move(g));
    return true;
}

// Every member of each named region's group, so no clip keeps a group id
// whose first member left it.
bool ungroup_clips(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    std::vector<model::Id> done;
    for (const Named& n : regions) {
        const model::Id group = n.region->clip_group;
        if (group == 0 || std::find(done.begin(), done.end(), group) != done.end()) continue;
        done.push_back(group);
        model::SetClipGroup u;
        u.playlist = n.playlist;
        for (const auto& t : in.staged.edit->tracks) {
            for (const auto& p : t->playlists) {
                if (p->id != n.playlist) continue;
                for (const model::Region& r : p->regions) {
                    if (r.clip_group == group) u.members.push_back({r.id, 0});
                }
            }
        }
        out.ops.emplace_back(std::move(u));
    }
    return true;
}

bool remove_fades(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<Named> regions;
    if (!named_regions(in, regions, why)) return false;
    for (const Named& n : regions) {
        if (n.region->fade_in.length > 0) {
            out.ops.emplace_back(model::SetFade{n.playlist, n.region->id, model::FadeEnd::In, {}});
        }
        if (n.region->fade_out.length > 0) {
            out.ops.emplace_back(model::SetFade{n.playlist, n.region->id, model::FadeEnd::Out, {}});
        }
    }
    return true;
}

// The region under `at` on each named track's active playlist faded from
// its start to `at`, or from `at` to its end, as Pro Tools' Fade to Start
// and Fade to End.
bool fade_to(const AgentCmdInput& in, AgentStagedOps& out, std::string& why, model::FadeEnd end) {
    std::vector<const model::TrackEdit*> tracks;
    model::Frames at = 0;
    if (!agent_cmd_tracks(in, tracks, why) || !in.args.frames("at", at, why)) return false;
    for (const model::TrackEdit* t : tracks) {
        const model::Playlist* p = agent_cmd_active_playlist(*t);
        if (p == nullptr) continue;
        for (const model::Region& r : p->regions) {
            if (at <= r.position || at >= r.end()) continue;
            model::Fade f;
            f.length = end == model::FadeEnd::In ? at - r.position : r.end() - at;
            out.ops.emplace_back(model::SetFade{p->id, r.id, end, f});
        }
    }
    return true;
}

bool fade_to_start(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return fade_to(in, out, why, model::FadeEnd::In);
}

bool fade_to_end(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return fade_to(in, out, why, model::FadeEnd::Out);
}

}  // namespace

const std::vector<AgentCmdEntry>& agent_region_cmds() {
    static const std::vector<AgentCmdEntry> table = {
        {"region.rename", rename_regions},
        {"region.colour", colour_regions, "colour"},
        {"clip.gain", clip_gain, "db"},
        {"clip.gain_up", clip_gain_up, "db"},
        {"clip.gain_down", clip_gain_down, "db"},
        {"clip.gain_line_clear", clear_gain_line},
        {"clip.group", group_clips},
        {"clip.ungroup", ungroup_clips},
        {"edit.fades_remove", remove_fades},
        {"edit.fade_to_start", fade_to_start},
        {"edit.fade_to_end", fade_to_end},
    };
    return table;
}

}  // namespace sonora
