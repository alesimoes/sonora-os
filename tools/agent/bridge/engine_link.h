// SPDX-License-Identifier: GPL-3.0-or-later
//
// The server's view of the engine (ai.agent_protocol §3.3 bridge/). Tools
// reach the engine only through this interface; the control-socket client
// that implements it binds to the ssp/1 wire of contracts/api
// agent_control.h (contract C1, ADR-0337), and the tests use a fake.
#pragma once

#include <string>
#include <string_view>

#include <sonora/json/json.h>

namespace sonora::agent::bridge {

inline constexpr std::string_view kAgentCapability = "agent.control";

class EngineLink {
public:
    virtual ~EngineLink() = default;

    virtual bool connected() const = 0;
    // From the engine's hello. Without agent.control every tool answers
    // "engine too old" (hello gate).
    virtual bool has_capability(std::string_view name) const = 0;
    virtual std::string engine_version() const = 0;
};

}  // namespace sonora::agent::bridge
