// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track a CommandTarget::Track command acts on (ADR-0348): the tool's
// "target" is the opaque id the session read issued ("trk:12"); the engine's
// AgentCommand::target is that track's index in display order. Pure, so the
// mapping is tested without an engine. The index is taken from the staged
// copy (agent.read), which has the live order unless this job staged a
// track.reorder; the engine checks the index names a track.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/model/model.h"

namespace sonora::agent::ssp {

// False, `why` for the agent, when `target` is not "trk:<id>" of a track in
// `session`.
bool track_index_of(const model::Snapshot& session, const std::string& target, int32_t& index,
                    std::string& why);

}  // namespace sonora::agent::ssp
