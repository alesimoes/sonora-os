// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0380 E2: the document commands of kAgentStagedCommands built as the
// model operations an interface would send, on the job's staged copy, so
// AgentSession stages them in its one Compound and one undo takes the job
// back. The interface builds these from its selection (ui/qt's
// EditController); the engine has none, so each reads its explicit targets
// from the tool's `target` and the argument (agent_cmd_args.h). Ids are
// taken from the staged copy's next_id upward, in member order.
//
// One file per domain: agent_cmd_tracks.cpp (tracks, playlists, VCAs,
// folders, groups, markers, strip toggles), agent_cmd_regions.cpp (regions
// and clips by id), agent_cmd_edit.cpp (ranges on tracks, automation).
// Control thread only: allocates, never reached from Session::process().
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "agent_cmd_args.h"
#include "sonora/agent_session.h"
#include "sonora/api/agent_control.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

struct AgentCmdInput {
    const model::Snapshot& staged;
    int32_t target;   // the track index of a CommandTarget::Track id, else -1
    AgentCmdArgs args;
};

using AgentCmdBuilder = bool (*)(const AgentCmdInput& in, AgentStagedOps& out, std::string& why);

struct AgentCmdEntry {
    const char* id;
    AgentCmdBuilder build;
    // The key a bare argument (no '=') stands for, as the interface's own
    // argument does ("Lead Vox" for track.rename, "3" for track.colour);
    // nullptr is "name".
    const char* bare = nullptr;
};

const std::vector<AgentCmdEntry>& agent_track_cmds();
const std::vector<AgentCmdEntry>& agent_region_cmds();
const std::vector<AgentCmdEntry>& agent_edit_cmds();

// True when one of the tables above builds `id`.
bool agent_cmd_builds(const std::string& id);

// `c` (a kAgentStagedCommands pair other than the import) as operations on
// `staged`. False, `why` starting with a kAgent* word or naming what is
// missing; nothing is built then.
bool agent_cmd_ops(const api::AgentCommand& c, const model::Snapshot& staged, AgentStagedOps& out,
                   std::string& why);

// --- shared by the domain files ---

// The tracks a command acts on: `tracks=` when given, else the target.
bool agent_cmd_tracks(const AgentCmdInput& in, std::vector<const model::TrackEdit*>& out,
                      std::string& why);
// The one track: the target, or a single `tracks=` id.
bool agent_cmd_track(const AgentCmdInput& in, const model::TrackEdit*& out, std::string& why);
const model::TrackEdit* agent_cmd_find_track(const model::Snapshot& s, model::Id id);
// The playlist that holds region `id` among every track's playlists.
const model::Region* agent_cmd_find_region(const model::Snapshot& s, model::Id id,
                                           model::Id& playlist);
const model::Playlist* agent_cmd_active_playlist(const model::TrackEdit& t);
// The text after kAgentPolicy, for a refusal.
std::string agent_cmd_refusal(const std::string& what);

}  // namespace sonora
