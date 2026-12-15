// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0380 U2: the agent's view, window, tool and selection commands, which
// the engine relays as EventKind::InterfaceCommand, run here as their key
// would. Each is read and checked again (only kAgentUiCommands ids), then
// handed to `defer`, so it runs after the poll that brought it and never
// while the adapter is delivering. No Qt here, so it is tested by calling it.
#pragma once

#include <functional>
#include <string>

#include "sonora/api/messages.h"

namespace sonora::ui {

class ControlAdapter;

// Runs one command on the interface's registry, as ShellModel::invokeWith
// does; false is a refusal, already shown to the operator.
using RunInterfaceCommand =
    std::function<bool(const std::string& command, int target, const std::string& argument)>;
// Queues work for after the current event loop turn.
using Defer = std::function<void(std::function<void()>)>;

// The sink for ControlAdapter::setInterfaceCommandSink().
std::function<void(const api::EngineEvent&)> interface_command_sink(RunInterfaceCommand run,
                                                                     Defer defer);

}  // namespace sonora::ui
