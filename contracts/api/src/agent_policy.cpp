// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0338's pure checks over the tables of api/agent_policy.h.
#include "sonora/api/agent_policy.h"

#include "sonora/command.h"

#include <cmath>
#include <cstdio>
#include <iterator>

namespace sonora::api {

namespace {

// Shortest readable form: "-70", "-0.5", "12.25".
std::string number(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}

bool listed(const std::string& id, const char* const* begin, const char* const* end) {
    for (const char* const* p = begin; p != end; ++p) {
        if (id == *p) return true;
    }
    return false;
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

bool check_agent_op(AgentProfile profile, const std::string& op, const std::string& tool,
                    std::string& why) {
    if (listed(op, std::begin(kAgentNeverOps), std::end(kAgentNeverOps))) {
        why = std::string(kAgentPolicy) + ": " + op + " is not an agent operation in any profile";
        return false;
    }
    if (profile == AgentProfile::Full) return true;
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

bool check_agent_value(AgentProfile profile, AgentLimit limit, double value, std::string& why) {
    const AgentRange& r = agent_range(limit);
    if (profile == AgentProfile::Full && std::isfinite(value)) return true;
    if (std::isfinite(value) && value >= r.min && value <= r.max) return true;
    why = std::string(kAgentPolicy) + ": " + r.name + " " +
          (std::isfinite(value) ? number(value) : std::string("non-finite")) + " " + r.unit +
          " is outside " + number(r.min) + ".." + number(r.max) + " " + r.unit;
    return false;
}

AgentBudget agent_budget(AgentProfile profile) {
    AgentBudget b;
    if (profile == AgentProfile::Full) {
        b.ops = 4096;
        b.calls = 5000;
        b.renders = 200;
        b.seconds = 4 * 3600;
    }
    return b;
}

bool check_agent_budget(AgentProfile profile, const AgentUsage& used, uint32_t ops, bool render,
                        std::string& why) {
    return check_agent_budget(agent_budget(profile), used, ops, render, why);
}

bool agent_command_destructive(const std::string& command) {
    return listed(command, std::begin(kAgentDestructiveCommands),
                  std::end(kAgentDestructiveCommands));
}

bool agent_op_destructive(const std::string& op) {
    return listed(op, std::begin(kAgentDestructiveOps), std::end(kAgentDestructiveOps));
}

bool check_agent_command_target(const std::string& command, int32_t target, std::string& why) {
    const CommandSpec* spec = find_command(command);
    if (spec == nullptr) {
        why = std::string(kAgentPolicy) + ": unknown command " + command;
        return false;
    }
    if (spec->target == CommandTarget::Track && target < 0) {
        why = std::string(kAgentPolicy) + ": " + command + " needs a target track";
        return false;
    }
    if (spec->target != CommandTarget::Track && target != -1) {
        why = std::string(kAgentPolicy) + ": " + command + " takes no target";
        return false;
    }
    return true;
}

bool agent_command_relayed(const std::string& command) {
    return listed(command, std::begin(kAgentUiCommands), std::end(kAgentUiCommands));
}

bool agent_command_mapped(const std::string& tool, const std::string& command) {
    if (tool == command) return true;
    if (tool == kAgentUiCommandTool) return agent_command_relayed(command);
    for (const AgentCommandTool& t : kAgentCommandTools) {
        if (tool == t.tool && command == t.command) return true;
    }
    return false;
}

bool check_agent_command(AgentProfile profile, AgentMode mode, const std::string& tool,
                         const std::string& command, bool recording, std::string& why) {
    if (profile == AgentProfile::Careful) {
        why = std::string(kAgentPolicy) + ": " + command +
              " needs the full profile; careful runs no command";
        return false;
    }
    if (listed(command, std::begin(kAgentNeverCommands), std::end(kAgentNeverCommands))) {
        why = std::string(kAgentPolicy) + ": " + command +
              " is not an agent command in any profile";
        return false;
    }
    if (listed(command, std::begin(kAgentInterfaceDocumentCommands),
               std::end(kAgentInterfaceDocumentCommands))) {
        why = std::string(kAgentPolicy) + ": " + command +
              " edits the insert at the interface's cursor, outside the job; stage it by insert "
              "id with insert.remove, insert.bypass, insert.move or insert.set_params";
        return false;
    }
    if (!agent_command_mapped(tool, command)) {
        why = std::string(kAgentPolicy) + ": " + tool + " does not run " + command;
        return false;
    }
    if (recording && command != kAgentStopCommand) {
        why = std::string(kAgentRecording) + ": only " + kAgentStopCommand + " runs";
        return false;
    }
    // Owner, 2026-11-21: approval always, Auto as Review.
    (void)mode;
    if (agent_command_destructive(command)) {
        why = std::string(kAgentDestructive) + ": " + command;
        return false;
    }
    return true;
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

bool check_agent_save(const std::string& command, std::size_t staged, std::string& why) {
    if (staged == 0) return true;
    for (const char* c : kAgentSaveCommands) {
        if (command != c) continue;
        why = std::string(kAgentPolicy) + ": " + command + " would leave out this job's " +
              std::to_string(staged) + (staged == 1 ? " staged change" : " staged changes") +
              ", which are not in the session yet; call agent.commit, then agent.begin and save";
        return false;
    }
    return true;
}

bool check_agent_commit(AgentJob job, bool measured_since_last_write, std::string& why) {
    if (job == AgentJob::General || measured_since_last_write) return true;
    why = std::string(kAgentUnmeasured) + " (" + agent_job_name(job) + " job)";
    return false;
}

bool agent_file_act_held(const std::string& command, bool overwrites_existing_file) {
    for (const AgentHeldFileAct& a : kAgentHeldFileActs) {
        if (command == a.command) return !a.on_overwrite || overwrites_existing_file;
    }
    return false;
}

bool agent_command_staged(const std::string& tool, const std::string& command) {
    for (const AgentCommandTool& t : kAgentStagedCommands) {
        if (tool == t.tool && command == t.command) return true;
    }
    return false;
}

bool agent_command_held(const std::string& tool, const std::string& command,
                        bool overwrites_existing_file) {
    if (!agent_command_destructive(command) || agent_command_staged(tool, command)) return false;
    // A listed file act is held on its own terms; any other destructive
    // command waits until the engine stages it (ADR-0380 §2).
    if (agent_file_act_held(command, true)) return agent_file_act_held(command, overwrites_existing_file);
    return true;
}

bool agent_op_removes(const std::string& op) {
    for (const char* o : kAgentRemovingOps) {
        if (op == o) return true;
    }
    return false;
}

}  // namespace sonora::api
