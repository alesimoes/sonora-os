// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0380 U2: the agent's view, window, tool and selection commands
// (kAgentUiCommands, api/agent_policy.h) relayed by the engine to the
// interface, which runs them on its own registry as a key would. The
// engine has no view and no selection; the document never changes here,
// so nothing is staged and no undo step is made.
//
// On the wire an EventKind::InterfaceCommand: `text` the command id, then
// one '\n' and the argument when there is one; `track` the target track
// index or -1; `insert` the agent session when the sender knows it, else
// 0; `frame` and `flags` 0. Not standing: an interface attached when it is
// posted runs it once.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/messages.h"

namespace sonora::api {

struct InterfaceCommand {
    std::string command;
    std::string argument;
    int32_t target = -1;
    bool operator==(const InterfaceCommand& o) const {
        return command == o.command && argument == o.argument && target == o.target;
    }
};

EngineEvent interface_command_event(const InterfaceCommand& c, uint64_t session);
// False, `why`, when `e` is not a well-formed InterfaceCommand.
bool read_interface_command(const EngineEvent& e, InterfaceCommand& out, std::string& why);
// Empty when the event is well formed: a kAgentUiCommands id, a target of
// -1 or more, flags and frame 0. The wire decoder asks this.
std::string interface_command_event_problem(const EngineEvent& e);

}  // namespace sonora::api
