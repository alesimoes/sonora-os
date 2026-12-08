// SPDX-License-Identifier: GPL-3.0-or-later
//
// The write tools of tracks, groups, VCA masters and folders (slice T3d,
// ai.agent_protocol section 14.5), and of the mixer: faders, sends, buses,
// routing and inserts, the Master's included (write_mix_ops.h). Each reads the staged session
// (agent.read), plans the model operations (track_plan.h) and stages them
// through agent.apply, so one job is one undo step and Review shows them as
// the diff. Tools that delete (track.delete, vca.delete) stay catalogue
// commands: the engine decides their destructiveness from the id.
#pragma once

#include <string>
#include <vector>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"
#include "track_plan.h"

namespace sonora::agent::ssp {

class WriteTrackProvider final : public ToolProvider {
public:
    WriteTrackProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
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
    ToolResult stage(const std::string& tool, const json::Value& args, model::Id floor,
                     bool may_retry);

    const SchemaCatalog& catalog_;
    bridge::AgentSession& session_;
};

}  // namespace sonora::agent::ssp
