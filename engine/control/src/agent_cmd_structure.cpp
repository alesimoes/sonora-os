// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan slice E2a: VCA masters, folders and groups (ADR-0048, ADR-0041) and
// markers, as the operations the interface sends, on tracks the agent
// names. Part of agent_track_cmds().
#include <string>
#include <utility>
#include <vector>

#include "agent_cmd.h"

namespace sonora {

namespace {

std::vector<model::Id> ids_of(const std::vector<const model::TrackEdit*>& tracks) {
    std::vector<model::Id> ids;
    for (const model::TrackEdit* t : tracks) ids.push_back(t->id);
    return ids;
}

bool contains(const std::vector<model::Id>& ids, model::Id id) {
    for (const model::Id i : ids) {
        if (i == id) return true;
    }
    return false;
}

std::string numbered(const char* what, std::size_t n) {
    return std::string(what) + " " + std::to_string(n + 1);
}

bool new_vca(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    model::SetVca v;
    v.vca = in.staged.next_id;
    v.name = in.args.has("name") ? in.args.text("name") : numbered("VCA", in.staged.edit->vcas.size());
    v.members = ids_of(tracks);
    out.ops.emplace_back(std::move(v));
    return true;
}

bool delete_vca(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    model::Id want = 0;
    if (in.args.has("vca") && !in.args.id("vca", "vca:", want, why)) return false;
    for (const model::Vca& v : in.staged.edit->vcas) {
        if (v.id == want || (want == 0 && v.name == in.args.text("name"))) {
            out.ops.emplace_back(model::RemoveVca{v.id});
            return true;
        }
    }
    why = agent_cmd_refusal(want != 0 ? "there is no VCA vca:" + std::to_string(want)
                                      : "there is no VCA named \"" + in.args.text("name") + "\"");
    return false;
}

bool new_folder(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    model::SetFolder f;
    f.folder = in.staged.next_id;
    f.name = in.args.has("name") ? in.args.text("name")
                                 : numbered("Folder", in.staged.edit->folders.size());
    f.members = ids_of(tracks);
    out.ops.emplace_back(std::move(f));
    return true;
}

// The folder named by `folder=`, or the one holding the target track.
bool dissolve_folder(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    model::Id want = 0;
    if (in.args.has("folder") && !in.args.id("folder", "fld:", want, why)) return false;
    const model::TrackEdit* t = nullptr;
    if (want == 0 && !agent_cmd_track(in, t, why)) return false;
    for (const model::Folder& f : in.staged.edit->folders) {
        if (f.id == want || (t != nullptr && contains(f.members, t->id))) {
            out.ops.emplace_back(model::RemoveFolder{f.id});
            return true;
        }
    }
    why = agent_cmd_refusal(t != nullptr ? t->name + " is in no folder"
                                         : "there is no folder fld:" + std::to_string(want));
    return false;
}

bool new_group(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    model::SetGroup g;
    g.group = in.staged.next_id;
    g.name = in.args.has("name") ? in.args.text("name") : numbered("Group", in.staged.edit->groups.size());
    g.members = ids_of(tracks);
    g.attrs = model::Group{}.attrs;
    out.ops.emplace_back(std::move(g));
    return true;
}

// The group `group=` names, or the target track's one group: a track in
// several must have the group named, so the agent never dissolves a guess.
bool group_of(const AgentCmdInput& in, const model::Group*& out, std::string& why) {
    model::Id want = 0;
    if (in.args.has("group") && !in.args.id("group", "grp:", want, why)) return false;
    const model::TrackEdit* t = nullptr;
    if (want == 0 && !agent_cmd_track(in, t, why)) return false;
    out = nullptr;
    for (const model::Group& g : in.staged.edit->groups) {
        if (g.id != want && (t == nullptr || !contains(g.members, t->id))) continue;
        if (out != nullptr) {
            why = agent_cmd_refusal(t->name + " is in several groups; name one: group=grp:7");
            return false;
        }
        out = &g;
    }
    if (out == nullptr) {
        why = agent_cmd_refusal(t != nullptr ? t->name + " is in no group"
                                             : "there is no group grp:" + std::to_string(want));
        return false;
    }
    return true;
}

bool dissolve_group(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::Group* g = nullptr;
    if (!group_of(in, g, why)) return false;
    out.ops.emplace_back(model::RemoveGroup{g->id});
    return true;
}

bool toggle_group_suspend(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::Group* g = nullptr;
    if (!group_of(in, g, why)) return false;
    model::SetGroup s;
    s.group = g->id;
    s.name = g->name;
    s.members = g->members;
    s.attrs = g->attrs;
    s.relative = g->relative;
    s.active = !g->active;
    out.ops.emplace_back(std::move(s));
    return true;
}

bool add_marker(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    model::Marker m;
    m.id = in.staged.next_id;
    if (!in.args.frames("at", m.position, why)) return false;
    if (in.args.has("length") && !in.args.frames("length", m.length, why)) return false;
    const std::size_t n = in.staged.edit->markers ? in.staged.edit->markers->markers.size() : 0;
    m.name = in.args.has("name") ? in.args.text("name") : numbered("Marker", n);
    out.ops.emplace_back(model::AddMarker{std::move(m)});
    return true;
}

}  // namespace

std::vector<AgentCmdEntry> agent_structure_cmds() {
    return {
        {"vca.new", new_vca},
        {"vca.delete", delete_vca},
        {"folder.new", new_folder},
        {"folder.dissolve", dissolve_folder},
        {"group.new", new_group},
        {"group.dissolve", dissolve_group},
        {"group.toggle_suspend", toggle_group_suspend},
        {"marker.add", add_marker},
    };
}

}  // namespace sonora
