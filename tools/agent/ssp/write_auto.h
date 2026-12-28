// SPDX-License-Identifier: GPL-3.0-or-later
//
// The automation and marker write tools (plan 14.1, slice T3e): automation.edit
// (EditAutomation), marker.move (MoveMarker, or
// SetMarkerRange when given a length) and marker.remove (RemoveMarker).
// Each turns its arguments into the one op_codec member the engine's
// agent.apply stages; the engine's policy, budget and model checks decide.
// Tempo, meter and the session key are agent.command tools (tempo.edit,
// session.key), which the engine makes into a SetSettings itself.
#pragma once

#include <string>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

class WriteAutoProvider final : public ToolProvider {
public:
    WriteAutoProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
        : catalog_(catalog), session_(session) {}

    // Only the tools whose schema loaded are offered.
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

// The op_codec bytes of one tool's member, from arguments that passed the
// schema. False, `why` naming the argument (an id that is not one of the
// engine's forms, a point out of order). Exposed for the tests.
bool build_auto_member(const std::string& tool, const json::Value& args, std::string& member,
                       std::string& why);

}  // namespace sonora::agent::ssp
