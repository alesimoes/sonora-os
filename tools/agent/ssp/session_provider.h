// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session tools (x-ssp-kind "session": agent.begin, agent.note,
// agent.diff, agent.commit, agent.rollback) and measure.render, over the
// engine's agent session. Their specs come from the schema catalogue, so a
// tool whose schema is missing is not offered.
#pragma once

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

class SessionProvider final : public ToolProvider {
public:
    // `default_mode` applies when agent.begin names none (the panel's
    // setting, passed on the command line).
    SessionProvider(const SchemaCatalog& catalog, bridge::AgentSession& session,
                    api::AgentMode default_mode);

    std::vector<ToolSpec> tools() const override;
    std::vector<ResourceSpec> resources() const override { return {}; }
    ToolResult call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx) override;
    bool read(const std::string&, json::Value&, std::string& error) override {
        error = "unknown resource";
        return false;
    }

private:
    ToolResult begin(const json::Value& args);

    const SchemaCatalog& catalog_;
    bridge::AgentSession& session_;
    api::AgentMode default_mode_;
};

// Every tool that runs a catalogue command through agent.command: the
// schema's "command" kind or a coverage.json command row. The argument is
// the tool's "argument" string, the reason its "reason".
class CommandProvider final : public ToolProvider {
public:
    CommandProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
        : catalog_(catalog), session_(session) {}

    // Without the typed "transport" tools: TransportProvider serves those,
    // since their argument is built from fields, not passed as text.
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

// The engine's index of the track `text` ("trk:12") names, read from the
// staged copy. False, `refusal` filled, otherwise.
bool resolve_track_target(bridge::AgentSession& session, const std::string& text, int32_t& target,
                          ToolResult& refusal);

}  // namespace sonora::agent::ssp
