// SPDX-License-Identifier: GPL-3.0-or-later
//
// The per-track mix commands the interface runs on its own registry
// (track.toggle_mute, track.toggle_solo, track.toggle_input_monitor) made
// available to the mix agent's agent.command with its target (ADR-0348).
// The engine registers no handler for them; as agent_session_state.h does
// for tempo and key, the track at `target` in the document the engine holds
// becomes the SetMix the interface would have sent, applied as any
// interface edit. No group spread: the agent names each track it means.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

bool is_agent_track_mix_command(const std::string& id);

// False, `why` naming the missing track or the reason it cannot (a MIDI
// track has no input to monitor).
bool agent_track_mix_op(const std::string& id, int32_t target, const model::Snapshot& now,
                        model::Operation& out, std::string& why);

// The same, as the ModelRequest Apply text handle() takes.
bool agent_track_mix_request(const std::string& id, int32_t target, const model::Snapshot& now,
                             std::string& request, std::string& why);

}  // namespace sonora
