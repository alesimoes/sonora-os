// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_cmd.h"

#include "sonora/api/agent_policy.h"

namespace sonora {

namespace {

const AgentCmdEntry* find_entry(const std::string& id) {
    for (const std::vector<AgentCmdEntry>* table :
         {&agent_track_cmds(), &agent_region_cmds(), &agent_edit_cmds()}) {
        for (const AgentCmdEntry& e : *table) {
            if (id == e.id) return &e;
        }
    }
    return nullptr;
}

}  // namespace

std::string agent_cmd_refusal(const std::string& what) {
    return std::string(api::kAgentPolicy) + ": " + what;
}

bool agent_cmd_builds(const std::string& id) { return find_entry(id) != nullptr; }

bool agent_cmd_ops(const api::AgentCommand& c, const model::Snapshot& staged, AgentStagedOps& out,
                   std::string& why) {
    out = AgentStagedOps{};
    const AgentCmdEntry* e = find_entry(c.command);
    if (e == nullptr) {
        why = agent_cmd_refusal(c.command + " is not staged by this engine");
        return false;
    }
    AgentCmdInput in{staged, c.target, {}};
    const bool bare = !c.argument.empty() && c.argument.find('=') == std::string::npos;
    const std::string text =
        bare ? std::string(e->bare != nullptr ? e->bare : "name") + "=" + c.argument : c.argument;
    if (!in.args.parse(text, why)) return false;
    if (!e->build(in, out, why)) return false;
    if (out.ops.empty()) {
        why = agent_cmd_refusal(c.command + " finds nothing to change");
        return false;
    }
    if (out.ops.size() > model::kMaxCompoundMembers) {
        why = agent_cmd_refusal(c.command + " would stage more than " +
                                std::to_string(model::kMaxCompoundMembers) +
                                " operations; name fewer tracks or a shorter range");
        out = AgentStagedOps{};
        return false;
    }
    return true;
}

const model::TrackEdit* agent_cmd_find_track(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == id) return t.get();
    }
    return nullptr;
}

bool agent_cmd_tracks(const AgentCmdInput& in, std::vector<const model::TrackEdit*>& out,
                      std::string& why) {
    out.clear();
    const auto& tracks = in.staged.edit->tracks;
    if (in.args.has("tracks")) {
        std::vector<model::Id> ids;
        if (!in.args.ids("tracks", "trk:", ids, why)) return false;
        for (const model::Id id : ids) {
            const model::TrackEdit* t = agent_cmd_find_track(in.staged, id);
            if (t == nullptr) {
                why = agent_cmd_refusal("there is no track trk:" + std::to_string(id));
                return false;
            }
            for (const model::TrackEdit* seen : out) {
                if (seen == t) {
                    why = agent_cmd_refusal("trk:" + std::to_string(id) + " named twice");
                    return false;
                }
            }
            out.push_back(t);
        }
        return true;
    }
    if (in.target < 0 || static_cast<std::size_t>(in.target) >= tracks.size()) {
        why = in.target < 0 ? agent_cmd_refusal("name the tracks: tracks=trk:1,trk:2")
                            : "there is no track " + std::to_string(in.target + 1);
        return false;
    }
    out.push_back(tracks[static_cast<std::size_t>(in.target)].get());
    return true;
}

bool agent_cmd_track(const AgentCmdInput& in, const model::TrackEdit*& out, std::string& why) {
    std::vector<const model::TrackEdit*> got;
    if (!agent_cmd_tracks(in, got, why)) return false;
    if (got.size() != 1) {
        why = agent_cmd_refusal("this command acts on one track");
        return false;
    }
    out = got[0];
    return true;
}

const model::Region* agent_cmd_find_region(const model::Snapshot& s, model::Id id,
                                           model::Id& playlist) {
    for (const auto& t : s.edit->tracks) {
        for (const auto& p : t->playlists) {
            for (const model::Region& r : p->regions) {
                if (r.id == id) {
                    playlist = p->id;
                    return &r;
                }
            }
        }
    }
    return nullptr;
}

const model::Playlist* agent_cmd_active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

}  // namespace sonora
