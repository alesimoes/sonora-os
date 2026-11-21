// SPDX-License-Identifier: GPL-3.0-or-later
//
// The server's half of ADR-0338 as a CallGate: the tool allow-list, the
// per-job budgets, the rate cap, and the rules on commit. Pure logic over
// tool names, results and an injected clock; it never sees the engine.
#pragma once

#include <deque>
#include <string>

#include "../ssp/call_gate.h"
#include "clock.h"
#include "limits.h"

namespace sonora::agent::policy {

// Owner default (2026-11-21): apply at the end of the job, one undo.
enum class ApplyMode { AutoApply, ReviewDiff };

enum class ToolFamily { Read, Write, Action, Measure, Session, Commit, Forbidden };

// The family of an ssp/1 tool name; Forbidden for any name outside the
// allow-list of ai.agent_protocol §3.1 (track removal, regions, transport,
// settings...), so a new tool is refused until it is listed here.
ToolFamily family_of(const std::string& tool);

class SessionPolicy final : public ssp::CallGate {
public:
    SessionPolicy(const Limits& limits, const Clock& clock, ApplyMode mode,
                  std::string intent);

    ssp::Admission admit(const std::string& tool, const json::Value& args) override;
    void record(const std::string& tool, const ssp::ToolResult& result) override;

    ApplyMode mode() const { return mode_; }
    // In review mode the model's commit ends the job with the diff held for
    // the operator; nothing reaches the document until the operator applies.
    bool commit_waits_for_operator() const { return mode_ == ApplyMode::ReviewDiff; }

    int tool_calls() const { return tool_calls_; }
    int staged_ops() const { return staged_ops_; }
    int measure_renders() const { return renders_; }

    // A new agent session (agent.begin) starts every count from zero.
    void reset();

private:
    ssp::Admission check_rate(std::int64_t now);
    bool needs_measure_before_commit() const;

    const Limits& limits_;
    const Clock& clock_;
    ApplyMode mode_;
    std::string intent_;
    std::int64_t started_ms_ = -1;
    std::deque<std::int64_t> recent_;  // call times inside the last second
    int tool_calls_ = 0;
    int staged_ops_ = 0;
    int renders_ = 0;
    bool written_since_measure_ = false;
};

}  // namespace sonora::agent::policy
