// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "ui" tools (ADR-0380 T2/U2): ui.command runs any kAgentUiCommands id
// (zoom, edit mode, tool, track height, a window, the insert cursor) on the
// interface, and sync.tracks opens Sync Tracks there, through agent.command;
// the engine relays them and stages nothing. The id is checked here first,
// so a document command never travels under the relay tool.
#pragma once

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

class UiProvider final : public ToolProvider {
public:
    UiProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
        : catalog_(catalog), session_(session) {}

    std::vector<ToolSpec> tools() const override { return catalog_.of_kind("ui"); }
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
