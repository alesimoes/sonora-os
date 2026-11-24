// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session-state commands the interface runs on its own (tempo.edit,
// session.key: CommandDomain::Interface) made available to the mix agent
// (ADR-0341, plan 14.1). The engine registers handlers only for Engine-domain
// ids, so agent.command would find nothing; here the document the engine
// already holds is turned into the model operation the interface would have
// sent (a SetSettings, or the key's Compound), and the host applies it as
// any interface edit. No selection exists in the engine, so positions are
// part of the argument.
#pragma once

#include <string>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

bool is_agent_session_state_command(const std::string& id);

// `argument` of tempo.edit: "<what>[@<from>[..<to>]]", frames of the
// session, where <what> is a tempo ("96", "96 bpm"), a ramp ("120>90", needs
// the range), a factor over the range ("x2", needs the range), a meter
// ("3/4", on the bar line nearest <from>) or "remove" (the change nearest
// <from>). session.key: "A minor", "Bb major" or "none".
// False, `why` naming the usage or the model's refusal.
bool agent_session_state_op(const std::string& id, const std::string& argument,
                            const model::Snapshot& now, model::Operation& out, std::string& why);

// The same, as the ModelRequest Apply text handle() takes.
bool agent_session_state_request(const std::string& id, const std::string& argument,
                                 const model::Snapshot& now, std::string& request,
                                 std::string& why);

}  // namespace sonora
