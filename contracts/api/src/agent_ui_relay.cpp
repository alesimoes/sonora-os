// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/agent_ui_relay.h"

#include "sonora/api/agent_policy.h"

namespace sonora::api {

EngineEvent interface_command_event(const InterfaceCommand& c, uint64_t session) {
    EngineEvent e;
    e.kind = EventKind::InterfaceCommand;
    e.track = c.target;
    e.insert = session;
    e.text = c.argument.empty() ? c.command : c.command + '\n' + c.argument;
    return e;
}

std::string interface_command_event_problem(const EngineEvent& e) {
    if (e.flags != 0 || e.frame != 0) return "an interface command with flags or a frame";
    if (e.track < -1) return "an interface command for track " + std::to_string(e.track);
    const std::string id = e.text.substr(0, e.text.find('\n'));
    // The interface runs what it is sent: only the relayed ids cross.
    if (!agent_command_relayed(id)) return "an interface command " + id + " the agent may not relay";
    return {};
}

bool read_interface_command(const EngineEvent& e, InterfaceCommand& out, std::string& why) {
    if (e.kind != EventKind::InterfaceCommand) {
        why = "not an interface command";
        return false;
    }
    why = interface_command_event_problem(e);
    if (!why.empty()) return false;
    const std::size_t nl = e.text.find('\n');
    out.command = e.text.substr(0, nl);
    out.argument = nl == std::string::npos ? std::string() : e.text.substr(nl + 1);
    out.target = e.track;
    return true;
}

}  // namespace sonora::api
