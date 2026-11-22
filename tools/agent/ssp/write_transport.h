// SPDX-License-Identifier: GPL-3.0-or-later
//
// The transport tools whose catalogue command takes an argument (plan
// ai.agent_protocol section 14, slice T3a): x-ssp-kind "transport". The
// model gives typed fields (a frame as an integer, a range as from/to, a
// ratio as a number); this provider checks them with the contract's own
// parsers (command.h, api/varispeed.h) and runs the command through
// agent.command with the argument text the key router takes.
//
// The transport and record commands without an argument (stop, record,
// record_ready, punch, toggles) stay generated "command" tools. Nothing here
// records or forges a take: the engine's recording hold refuses every
// command but transport.stop while a take is in flight (kAgentRecording).
#pragma once

#include <string>
#include <vector>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

inline constexpr const char* kTransportKind = "transport";

// The argument text `command` takes from a transport tool's `args`, checked.
// False with `why` naming the field when the fields are missing, out of
// range or out of order, or when `command` is not a transport command with
// an argument. An empty `argument` with true means "no argument" (a play
// with no range).
bool transport_argument(const std::string& command, const json::Value& args,
                        std::string& argument, std::string& why);

class TransportProvider final : public ToolProvider {
public:
    TransportProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
        : catalog_(catalog), session_(session) {}

    std::vector<ToolSpec> tools() const override;
    std::vector<ResourceSpec> resources() const override { return {}; }
    ToolResult call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx) override;
    bool read(const std::string&, json::Value&, std::string& error) override {
        error = "unknown resource";
        return false;
    }

private:
    const SchemaCatalog& catalog_;
    bridge::AgentSession& session_;
};

}  // namespace sonora::agent::ssp
