// SPDX-License-Identifier: GPL-3.0-or-later
//
// The server's view of the engine (ai.agent_protocol §3.3 bridge/). Tools
// reach the engine only through this interface: SocketEngineLink speaks the
// control socket (api/agent_control.h, ADR-0337/0341), the tests use a
// fake over the contract's FakeAgentSession.
#pragma once

#include <string>
#include <string_view>

#include "sonora/api/agent_control.h"

namespace sonora::agent::bridge {

inline constexpr std::string_view kAgentCapability = api::kCapabilityAgentControl;

class EngineLink {
public:
    enum class Reply {
        Ok,        // `text` is the reply's message
        Refused,   // `text` is the refusal, starting with a kAgent* word
        Lost,      // no engine, or the connection dropped; `text` says why
    };

    virtual ~EngineLink() = default;

    // Connects and reads the engine's hello when not connected yet; true
    // when a greeted connection is up. Cheap when it already is.
    virtual bool ensure_connected() = 0;
    // From the engine's hello. Without agent.control every tool answers
    // "engine too old" (hello gate).
    virtual bool has_capability(std::string_view name) const = 0;

    // One command request, answered by its CommandReply. Never called
    // before ensure_connected() returned true.
    virtual Reply request(const char* command, const std::string& argument,
                          std::string& text) = 0;
};

}  // namespace sonora::agent::bridge
