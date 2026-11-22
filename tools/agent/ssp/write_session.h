// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice T3f (ai.agent_protocol section 14): the session, file, import and
// bounce tools. Document edits (RelinkSource, SetSettings) are staged with
// agent.apply as op_codec bytes; everything else is one agent.command whose
// catalogue id and destructiveness come from the contract
// (kAgentCommandTools, kAgentDestructiveCommands), never from the tool.
// Files are the engine's: it moves a file it would replace to the session's
// trash (ADR-0341 section 6) and refuses a path a take in progress writes.
#pragma once

#include <string>
#include <vector>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// The tools this provider serves and the catalogue id each runs; an empty
// command is a staged document edit.
struct SessionWriteTool {
    const char* tool;
    const char* command;
};
extern const SessionWriteTool kSessionWriteTools[];
extern const std::size_t kSessionWriteToolCount;

// The argument each command tool sends, built from its JSON arguments
// (already schema-checked). False with `why` naming the field.
bool session_command_argument(const std::string& tool, const json::Value& args,
                              std::string& argument, std::string& why);

class SessionWriteProvider final : public ToolProvider {
public:
    SessionWriteProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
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
    ToolResult relink(const json::Value& args);
    ToolResult settings(const json::Value& args);

    const SchemaCatalog& catalog_;
    bridge::AgentSession& session_;
};

}  // namespace sonora::agent::ssp
