// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report (protocol 129, plan engine.bounce_realtime_lead B2): a read
// of the engine's published delay compensation and each insert's latency.
// The numbers live in the engine's state block, not in the session document
// the other reads view, so this one asks the engine's "latency.report"
// command through agent.command and hands back the JSON it answers. It
// changes nothing; like every agent.command it needs the Full profile.
#pragma once

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// The report in the reply's message text, as the tool's data. False with
// `refusal` set when the text is not a JSON object.
bool latency_report_data(const std::string& message, json::Value& data, ToolResult& refusal);

class LatencyProvider final : public ToolProvider {
public:
    LatencyProvider(const SchemaCatalog& catalog, bridge::AgentSession& session)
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
