// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_provider.h"

#include <utility>

#include "command_target.h"
#include "refusal.h"
#include "sonora/command.h"
#include "sonora/model/session_file.h"

namespace sonora::agent::ssp {
namespace {

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

api::AgentJob job_of(const std::string& name) {
    if (name == "mix") return api::AgentJob::Mix;
    if (name == "master") return api::AgentJob::Master;
    return api::AgentJob::General;
}

ToolResult unknown(const std::string& tool) {
    ToolResult r;
    r.is_error = true;
    r.word = api::kAgentPolicy;
    r.message = std::string(api::kAgentPolicy) + ": " + tool + " is not served here";
    return r;
}

}  // namespace

SessionProvider::SessionProvider(const SchemaCatalog& catalog, bridge::AgentSession& session,
                                 api::AgentMode default_mode)
    : catalog_(catalog), session_(session), default_mode_(default_mode) {}

std::vector<ToolSpec> SessionProvider::tools() const {
    std::vector<ToolSpec> out = catalog_.of_kind("session");
    if (const ToolSpec* m = catalog_.find("measure.render")) out.push_back(*m);
    return out;
}

ToolResult SessionProvider::begin(const json::Value& args) {
    api::AgentMode mode = default_mode_;
    const std::string asked = text_arg(args, "mode");
    if (asked == "auto") mode = api::AgentMode::Auto;
    if (asked == "review") mode = api::AgentMode::Review;
    return session_.begin(text_arg(args, "intent"), mode, job_of(text_arg(args, "job")));
}

ToolResult SessionProvider::call(const std::string& tool, const json::Value& args,
                                 const CallContext&) {
    if (tool == "agent.begin") return begin(args);
    if (tool == "agent.note") return session_.note(text_arg(args, "text"));
    if (tool == "agent.diff") return session_.diff();
    if (tool == "agent.commit") return session_.commit(text_arg(args, "summary"));
    if (tool == "agent.rollback") return session_.rollback();
    if (tool == "measure.render") return session_.measure();
    return unknown(tool);
}

std::vector<ToolSpec> CommandProvider::tools() const {
    std::vector<ToolSpec> out;
    for (ToolSpec& s : catalog_.commands())
        // plan.propose takes typed fields (family, scope, from_refx), not an
        // "argument" text: RefxProvider serves it. render.subset takes typed
        // fields too: RenderProvider serves it. latency.report answers
        // structured data, not a message: LatencyProvider serves it.
        if (s.kind != "transport" && s.name != "plan.propose" && s.name != "render.subset" &&
            s.name != "latency.report")
            out.push_back(std::move(s));
    return out;
}

ToolResult CommandProvider::call(const std::string& tool, const json::Value& args,
                                 const CallContext&) {
    const ToolSpec* spec = catalog_.find(tool);
    // A typed transport tool never runs here with its fields dropped.
    if (!spec || spec->command.empty() || spec->kind == "transport" || tool == "plan.propose" ||
        tool == "render.subset" || tool == "latency.report")
        return unknown(tool);
    int32_t target = -1;
    const CommandSpec* c = find_command(spec->command);
    if (c && c->target == CommandTarget::Track) {
        ToolResult refusal;
        if (!resolve_track_target(session_, text_arg(args, "target"), target, refusal)) return refusal;
    }
    return session_.command(tool, spec->command, text_arg(args, "argument"),
                            text_arg(args, "reason"), target);
}

// The engine's index of the track the tool names, from the staged copy.
bool resolve_track_target(bridge::AgentSession& session, const std::string& text, int32_t& target,
                          ToolResult& refusal) {
    std::string bytes;
    if (!session.read(bytes, refusal)) return false;
    model::Loaded loaded;
    model::LoadError error;
    std::string why;
    if (!model::deserialize(bytes, loaded, error)) {
        why = "the staged session does not read: " + error.text();
        refusal.word = kWordEngineLost;
    } else if (track_index_of(loaded.snapshot, text, target, why)) {
        return true;
    } else {
        refusal.word = kWordInvalidArguments;
    }
    refusal.is_error = true;
    refusal.message = why;
    return false;
}

}  // namespace sonora::agent::ssp
