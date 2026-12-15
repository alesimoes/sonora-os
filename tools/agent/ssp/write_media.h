// SPDX-License-Identifier: GPL-3.0-or-later
//
// source.import_file (ADR-0380 §4, slice T1): an audio file by its absolute
// path, as the agent.command the contract maps (kAgentCommandTools) and the
// engine stages (kAgentStagedCommands): it copies the file into the
// session and stages AddSource, AddTrack and PlaceRegion in the job, so
// the commit's one undo step takes the import back. The argument is
// api/agent_import_file.h's; the track is named by the session read's id.
#pragma once

#include <string>
#include <vector>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// The argument agent.command carries, from the schema-checked arguments.
// False, `why` naming the field.
bool import_file_argument(const json::Value& args, std::string& argument, std::string& why);

class MediaProvider final : public ToolProvider {
public:
    MediaProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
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
