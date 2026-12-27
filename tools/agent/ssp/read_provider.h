// SPDX-License-Identifier: GPL-3.0-or-later
//
// The read tools and their resources (slice T2, ai.agent_protocol §14.1):
// session.info, session.read, tracks.list, track.get, regions.list,
// sources.list, groups.list, mixer.read, insert.get, automation.read, transport.read and
// timeline.read, each also an ssp:// resource (ssp://session, tracks,
// mixer, groups, sources, transport, timeline: the first page, another with
// "?offset=50&limit=20") for clients that read resources. Every answer is a view of the staged session document the
// engine's agent.read returns, so a read sees the agent's own pending
// changes, needs an open agent session, and costs one engine request.
// Specs come from the schema catalogue: a tool whose schema is missing is
// not offered, and a tool the engine cannot answer has no view (READS.md).
#pragma once

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// Where the staged session document comes from; the tests hand a fake.
class SessionSource {
public:
    virtual ~SessionSource() = default;
    // False with `refusal` set when no document can be had now (no agent
    // session open, the engine refused, the bytes do not parse).
    virtual bool fetch(json::Value& doc, ToolResult& refusal) = 0;
};

class AgentSessionSource final : public SessionSource {
public:
    explicit AgentSessionSource(bridge::AgentSession& session) : session_(session) {}
    bool fetch(json::Value& doc, ToolResult& refusal) override;

private:
    bridge::AgentSession& session_;
};

class ReadProvider final : public ToolProvider {
public:
    ReadProvider(const SchemaCatalog& catalog, SessionSource& source)
        : catalog_(catalog), source_(source) {}

    std::vector<ToolSpec> tools() const override;
    std::vector<ResourceSpec> resources() const override;
    ToolResult call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx) override;
    bool read(const std::string& uri, json::Value& out, std::string& error) override;

private:
    const SchemaCatalog& catalog_;
    SessionSource& source_;
};

}  // namespace sonora::agent::ssp
