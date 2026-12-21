// SPDX-License-Identifier: GPL-3.0-or-later
//
// render.subset and render.solo (plan finisher.role_rack §11b, slice G1):
// both run mix.render_subset (api/subset_render.h) through agent.command,
// the pair kAgentCommandTools maps. The document is never changed: the
// engine bounces a copy of the mix offline into "Bounced Files". The answer
// carries the render id, the file's name the tool chose, so measure.file
// can name the render once the engine's Bounce event says it is done.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// The argument a render tool sends for its JSON arguments (already
// schema-checked), with `name` as the render id. False with `why`.
bool render_command_argument(const std::string& tool, const json::Value& args,
                             const std::string& name, std::string& argument, std::string& why);

class RenderProvider final : public ToolProvider {
public:
    RenderProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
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
    std::string next_name();

    const SchemaCatalog& catalog_;
    bridge::AgentSession& session_;
    uint64_t count_ = 0;
};

}  // namespace sonora::agent::ssp
