// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session on the engine, as the server holds it: agent.begin
// with the per-launch token, then the session's commands (api/
// agent_control.h). Every engine refusal comes back as a ToolResult whose
// word is the kAgent* the text starts with.
//
// Profile (ADR-0341): the server asks for Full when it was told to; an
// engine whose launch configuration does not grant Full refuses with
// kAgentPolicy, and the server begins again as Careful. The job the engine
// granted goes to the policy through JobObserver.
#pragma once

#include <string>
#include <vector>

#include "../policy/job.h"
#include "../ssp/tool_provider.h"
#include "engine_link.h"

namespace sonora::agent::bridge {

class AgentSession {
public:
    // `token` is SONORA_AGENT_TOKEN's value; it leaves this object only
    // inside agent.begin's argument.
    AgentSession(EngineLink& link, std::string token, bool want_full,
                 policy::JobObserver& observer);

    ssp::ToolResult begin(const std::string& intent, api::AgentMode mode, api::AgentJob job);
    ssp::ToolResult note(const std::string& text);
    ssp::ToolResult diff();
    ssp::ToolResult measure();
    ssp::ToolResult commit(const std::string& summary);
    ssp::ToolResult rollback();
    // One write tool's members, op_codec bytes (slice T3 builds them).
    ssp::ToolResult apply(const std::string& tool, const std::string& reason,
                          std::vector<std::string> members);
    // One catalogue command that is not a document edit (agent.command).
    // `target` is the track index of a CommandTarget::Track id (ADR-0348),
    // -1 for any other.
    ssp::ToolResult command(const std::string& tool, const std::string& command,
                            const std::string& argument, const std::string& reason,
                            int32_t target = -1);
    // The staged copy as session-file bytes (agent.read), for slice T2.
    bool read(std::string& bytes, ssp::ToolResult& refusal);

    bool open() const { return !session_.empty(); }
    const policy::GrantedJob& job() const { return job_; }

private:
    EngineLink::Reply ask(const char* command, const std::string& argument, std::string& text);
    ssp::ToolResult failure(EngineLink::Reply reply, const std::string& text);
    ssp::ToolResult needs_session() const;
    bool try_begin(const api::AgentBegin& b, std::string& text, EngineLink::Reply& reply);
    void end();

    EngineLink& link_;
    std::string token_;
    bool want_full_;
    policy::JobObserver& observer_;
    std::string session_;
    uint64_t base_revision_ = 0;
    policy::GrantedJob job_;
};

}  // namespace sonora::agent::bridge
