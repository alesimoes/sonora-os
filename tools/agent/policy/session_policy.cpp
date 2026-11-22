// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_policy.h"

#include <cstring>
#include <string>
#include <utility>

namespace sonora::agent::policy {
namespace {

ssp::Admission refuse(const std::string& why) {
    // The contract's checks start `why` with their kAgent* word.
    for (const char* w : {api::kAgentBudget, api::kAgentUnmeasured, api::kAgentRecording,
                          api::kAgentDestructive}) {
        if (why.compare(0, std::strlen(w), w) == 0) return {false, w, why};
    }
    return {false, api::kAgentPolicy, why};
}

ssp::Admission allowed() { return {}; }

bool is_kind(const ssp::ToolSpec& t, const char* kind) { return t.kind == kind; }
bool is_measure(const ssp::ToolSpec& t) { return t.name == "measure.render"; }
bool is_commit(const ssp::ToolSpec& t) { return t.name == "agent.commit"; }
bool is_begin(const ssp::ToolSpec& t) { return t.name == "agent.begin"; }

}  // namespace

void SessionPolicy::job_began(const GrantedJob& job) {
    in_job_ = true;
    job_ = job;
    usage_ = api::AgentUsage{};
    started_ms_ = clock_.now_ms();
    written_since_measure_ = false;
}

void SessionPolicy::job_ended() {
    in_job_ = false;
    usage_ = api::AgentUsage{};
    written_since_measure_ = false;
}

ssp::Admission SessionPolicy::check_rate(std::int64_t now) {
    while (!recent_.empty() && now - recent_.front() >= 1000) recent_.pop_front();
    const uint32_t cap = job_.budget.calls_per_second;
    if (recent_.size() >= cap)
        return refuse(std::string(api::kAgentBudget) + ": at most " + std::to_string(cap) +
                      " tool calls per second");
    recent_.push_back(now);
    return allowed();
}

ssp::Admission SessionPolicy::check_write(const ssp::ToolSpec& tool,
                                          const json::Value& args) const {
    std::string why;
    for (const std::string& op : tool.ops)
        if (!api::check_agent_op(job_.profile, op, tool.name, why)) return refuse(why);
    for (const ssp::LimitedField& f : tool.limits) {
        const json::Value* v = args.find(f.property);
        double x = 0;
        if (!v || !v->to_double(x)) continue;   // absent: the schema said optional
        const api::AgentRange* range = api::find_agent_range(f.limit);
        if (!range)
            return refuse(std::string(api::kAgentPolicy) + ": " + tool.name + " names no known range " +
                          f.limit);
        if (!api::check_agent_value(job_.profile, range->limit, x, why)) return refuse(why);
    }
    return allowed();
}

ssp::Admission SessionPolicy::check_spend(const ssp::ToolSpec& tool, std::int64_t now) const {
    api::AgentUsage used = usage_;
    used.seconds = static_cast<uint32_t>((now - started_ms_) / 1000);
    const uint32_t ops = is_kind(tool, "write") ? 1 : 0;
    std::string why;
    if (!api::check_agent_budget(job_.budget, used, ops, is_measure(tool), why)) return refuse(why);
    return allowed();
}

ssp::Admission SessionPolicy::check_kind(const ssp::ToolSpec& tool,
                                         const json::Value& args) const {
    std::string why;
    if (is_kind(tool, "write")) return check_write(tool, args);
    if (!tool.command.empty()) {
        // Recording is the engine's to know; it refuses or holds there. A
        // destructive command in Review is the engine's to queue for the
        // operator, so that refusal is not the server's.
        if (!api::check_agent_command(job_.profile, job_.mode, tool.name, tool.command, false, why) &&
            why.compare(0, std::strlen(api::kAgentDestructive), api::kAgentDestructive) != 0)
            return refuse(why);
        return allowed();
    }
    if (is_commit(tool) &&
        !api::check_agent_commit(job_.job, !written_since_measure_, why))
        return refuse(why);
    return allowed();
}

ssp::Admission SessionPolicy::admit(const ssp::ToolSpec& tool, const json::Value& args) {
    if (tool.kind.empty())
        return refuse(std::string(api::kAgentPolicy) + ": " + tool.name + " is not an ssp/1 tool");
    const std::int64_t now = clock_.now_ms();
    if (ssp::Admission rate = check_rate(now); !rate.allowed) return rate;
    // Outside a job only reads and agent.begin mean anything; the engine
    // answers kAgentNoSession to the rest, and nothing is spent.
    if (!in_job_) return allowed();
    if (is_begin(tool)) return allowed();
    if (ssp::Admission k = check_kind(tool, args); !k.allowed) return k;
    if (ssp::Admission b = check_spend(tool, now); !b.allowed) return b;
    ++usage_.calls;
    return allowed();
}

void SessionPolicy::record(const ssp::ToolSpec& tool, const ssp::ToolResult& result) {
    if (result.is_error || !in_job_) return;
    if (is_kind(tool, "write")) {
        // The engine counts what it staged; a preset expands to several.
        std::int64_t staged = 0;
        const json::Value* s = result.data.find("staged");
        if (s && s->to_int64(staged) && staged >= 0)
            usage_.ops = static_cast<uint32_t>(staged);
        else
            ++usage_.ops;
        written_since_measure_ = true;
    } else if (is_measure(tool)) {
        ++usage_.renders;
        written_since_measure_ = false;
    }
}

}  // namespace sonora::agent::policy
