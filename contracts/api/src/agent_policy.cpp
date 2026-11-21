// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0338's pure checks over the tables of api/agent_policy.h.
#include "sonora/api/agent_policy.h"

#include <cmath>
#include <cstdio>

namespace sonora::api {

namespace {

// Shortest readable form: "-70", "-0.5", "12.25".
std::string number(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}

}  // namespace

const AgentOpRule* find_agent_op(const std::string& op) {
    for (const AgentOpRule& r : kAgentAllowedOps) {
        if (op == r.op) return &r;
    }
    return nullptr;
}

const AgentRange* find_agent_range(const std::string& name) {
    for (const AgentRange& r : kAgentRanges) {
        if (name == r.name) return &r;
    }
    return nullptr;
}

const AgentRange& agent_range(AgentLimit limit) {
    for (const AgentRange& r : kAgentRanges) {
        if (r.limit == limit) return r;
    }
    return kAgentRanges[0];
}

bool check_agent_op(const std::string& op, const std::string& tool, std::string& why) {
    for (const char* f : kAgentForbiddenOps) {
        if (op == f) {
            why = std::string(kAgentPolicy) + ": " + op + " is not an ssp/1 operation";
            return false;
        }
    }
    const AgentOpRule* rule = find_agent_op(op);
    if (rule == nullptr) {
        why = std::string(kAgentPolicy) + ": " + op + " is not on the allow-list";
        return false;
    }
    bool tool_ok = false;
    for (const AgentOpRule& r : kAgentAllowedOps) {
        if (op == r.op && tool == r.tool) tool_ok = true;
    }
    // preset.apply and plan steps expand to insert and mix operations.
    if (tool == "preset.apply" || tool == "plan.propose") tool_ok = true;
    if (!tool_ok) {
        why = std::string(kAgentPolicy) + ": " + op + " is staged by " + rule->tool + ", not " +
              tool;
        return false;
    }
    return true;
}

bool check_agent_value(AgentLimit limit, double value, std::string& why) {
    const AgentRange& r = agent_range(limit);
    if (std::isfinite(value) && value >= r.min && value <= r.max) return true;
    why = std::string(kAgentPolicy) + ": " + r.name + " " +
          (std::isfinite(value) ? number(value) : std::string("non-finite")) + " " + r.unit +
          " is outside " + number(r.min) + ".." + number(r.max) + " " + r.unit;
    return false;
}

bool check_agent_budget(const AgentBudget& budget, const AgentUsage& used, uint32_t ops,
                        bool render, std::string& why) {
    const char* what = nullptr;
    uint32_t cap = 0;
    if (used.calls + 1 > budget.calls) {
        what = "tool calls";
        cap = budget.calls;
    } else if (used.ops + ops > budget.ops) {
        what = "staged operations";
        cap = budget.ops;
    } else if (render && used.renders + 1 > budget.renders) {
        what = "measure renders";
        cap = budget.renders;
    } else if (used.seconds >= budget.seconds) {
        what = "seconds";
        cap = budget.seconds;
    }
    if (what == nullptr) return true;
    why = std::string(kAgentBudget) + ": " + std::to_string(cap) + " " + what +
          " per job; commit or roll back";
    return false;
}

bool check_agent_commit(AgentJob job, bool measured_since_last_write, std::string& why) {
    if (job == AgentJob::General || measured_since_last_write) return true;
    why = std::string(kAgentUnmeasured) + " (" + agent_job_name(job) + " job)";
    return false;
}

}  // namespace sonora::api
