// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_policy.h"

#include <string_view>
#include <utility>

#include "refusal.h"

namespace sonora::agent::policy {
namespace {

constexpr std::string_view kRead[] = {
    "session.read", "catalog.list", "meters.read", "transport.read",
    "presets.list", "presets.get", "analysis.get", "agent.diff"};
constexpr std::string_view kWrite[] = {
    "bus.add", "aux.add", "send.add", "send.set", "send.remove", "insert.add",
    "insert.move", "insert.bypass", "insert.set_params", "insert.remove",
    "strip.set", "bus.set", "route.set_output", "group.set", "vca.set",
    "folder.set", "strip.rename", "strip.colour", "preset.apply"};
constexpr std::string_view kAction[] = {"analyze.run", "plan.propose"};
constexpr std::string_view kSession[] = {"agent.begin", "agent.rollback",
                                         "agent.note"};

template <std::size_t N>
bool listed(const std::string_view (&names)[N], const std::string& tool) {
    for (auto n : names)
        if (n == tool) return true;
    return false;
}

ssp::Admission refuse(const char* word, std::string message) {
    return ssp::Admission{false, word, std::move(message)};
}

}  // namespace

ToolFamily family_of(const std::string& tool) {
    if (listed(kRead, tool)) return ToolFamily::Read;
    if (listed(kWrite, tool)) return ToolFamily::Write;
    if (listed(kAction, tool)) return ToolFamily::Action;
    if (tool == "measure.render") return ToolFamily::Measure;
    if (listed(kSession, tool)) return ToolFamily::Session;
    if (tool == "agent.commit") return ToolFamily::Commit;
    return ToolFamily::Forbidden;
}

SessionPolicy::SessionPolicy(const Limits& limits, const Clock& clock,
                             ApplyMode mode, std::string intent)
    : limits_(limits), clock_(clock), mode_(mode), intent_(std::move(intent)) {}

void SessionPolicy::reset() {
    started_ms_ = -1;
    recent_.clear();
    tool_calls_ = 0;
    staged_ops_ = 0;
    renders_ = 0;
    written_since_measure_ = false;
}

ssp::Admission SessionPolicy::check_rate(std::int64_t now) {
    while (!recent_.empty() && now - recent_.front() >= 1000) recent_.pop_front();
    if (static_cast<int>(recent_.size()) >= limits_.max_calls_per_second)
        return refuse(kWordBudget, "at most " +
                                       std::to_string(limits_.max_calls_per_second) +
                                       " tool calls per second");
    recent_.push_back(now);
    return {};
}

bool SessionPolicy::needs_measure_before_commit() const {
    // §3.4 (a): a mix or master job must measure after its last write.
    return (intent_ == "mix" || intent_ == "master") && written_since_measure_;
}

ssp::Admission SessionPolicy::admit(const std::string& tool, const json::Value&) {
    const ToolFamily family = family_of(tool);
    if (family == ToolFamily::Forbidden)
        return refuse(kWordPolicy, "this tool is not on the ssp/1 allow-list");

    const std::int64_t now = clock_.now_ms();
    if (started_ms_ < 0) started_ms_ = now;
    if (now - started_ms_ > limits_.max_wall_ms)
        return refuse(kWordBudget, "the job ran past its " +
                                       std::to_string(limits_.max_wall_ms / 60000) +
                                       " minute limit");
    if (tool_calls_ >= limits_.max_tool_calls)
        return refuse(kWordBudget, "the job used all " +
                                       std::to_string(limits_.max_tool_calls) +
                                       " tool calls");
    if (auto rate = check_rate(now); !rate.allowed) return rate;
    ++tool_calls_;

    if (family == ToolFamily::Write && staged_ops_ >= limits_.max_staged_ops)
        return refuse(kWordBudget, "one job stages at most " +
                                       std::to_string(limits_.max_staged_ops) +
                                       " operations (one undo step)");
    if (family == ToolFamily::Measure && renders_ >= limits_.max_measure_renders)
        return refuse(kWordBudget, "one job renders at most " +
                                       std::to_string(limits_.max_measure_renders) +
                                       " measurements");
    if (family == ToolFamily::Commit && needs_measure_before_commit())
        return refuse(kWordPolicy,
                      "call measure.render after the last change before commit");
    return {};
}

void SessionPolicy::record(const std::string& tool, const ssp::ToolResult& result) {
    if (result.is_error) return;
    switch (family_of(tool)) {
    case ToolFamily::Write: {
        // A preset expands to several operations; the provider says how many.
        std::int64_t n = 1;
        if (const json::Value* staged = result.data.find("staged_ops"))
            staged->to_int64(n);
        staged_ops_ += static_cast<int>(n < 1 ? 1 : n);
        written_since_measure_ = true;
        break;
    }
    case ToolFamily::Measure:
        ++renders_;
        written_since_measure_ = false;
        break;
    case ToolFamily::Commit:
        staged_ops_ = 0;
        written_since_measure_ = false;
        break;
    default:
        break;
    }
    if (tool == "agent.rollback") {
        staged_ops_ = 0;
        written_since_measure_ = false;
    }
}

}  // namespace sonora::agent::policy
