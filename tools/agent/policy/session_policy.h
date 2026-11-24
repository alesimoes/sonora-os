// SPDX-License-Identifier: GPL-3.0-or-later
//
// The server's half of ADR-0338/0341 as a CallGate. The tables and checks
// are the contract's (api/agent_policy.h: check_agent_op, check_agent_value,
// check_agent_budget, check_agent_command, check_agent_commit), applied with
// the profile the engine granted at agent.begin; this class only knows
// which check a tool's schema asks for and keeps the job's usage. The
// engine checks everything again: neither side trusts the other.
#pragma once

#include <cstdint>
#include <deque>

#include "../ssp/call_gate.h"
#include "clock.h"
#include "job.h"
#include "sonora/api/agent_policy.h"

namespace sonora::agent::policy {

class SessionPolicy final : public ssp::CallGate, public JobObserver {
public:
    explicit SessionPolicy(const Clock& clock) : clock_(clock) {}

    ssp::Admission admit(const ssp::ToolSpec& tool, const json::Value& args) override;
    void record(const ssp::ToolSpec& tool, const ssp::ToolResult& result) override;

    void job_began(const GrantedJob& job) override;
    void job_ended() override;

    bool in_job() const { return in_job_; }
    const GrantedJob& job() const { return job_; }
    const api::AgentUsage& usage() const { return usage_; }

private:
    ssp::Admission check_rate(std::int64_t now);
    ssp::Admission check_write(const ssp::ToolSpec& tool, const json::Value& args) const;
    ssp::Admission check_spend(const ssp::ToolSpec& tool, std::int64_t now) const;
    ssp::Admission check_kind(const ssp::ToolSpec& tool, const json::Value& args) const;

    const Clock& clock_;
    bool in_job_ = false;
    GrantedJob job_;
    api::AgentUsage usage_;
    std::int64_t started_ms_ = 0;
    std::deque<std::int64_t> recent_;   // call times inside the last second
    bool written_since_measure_ = false;
};

}  // namespace sonora::agent::policy
