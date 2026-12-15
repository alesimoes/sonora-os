// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui_provider.h"

#include "refusal.h"
#include "session_provider.h"
#include "sonora/api/agent_policy.h"
#include "sonora/command.h"

namespace sonora::agent::ssp {

namespace {

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

ToolResult refused(const char* word, const std::string& message) {
    ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = message;
    return r;
}

}  // namespace

ToolResult UiProvider::call(const std::string& tool, const json::Value& args, const CallContext&) {
    const std::string reason = text_arg(args, "reason");
    if (tool == "sync.tracks") return session_.command(tool, "edit.sync_tracks", "", reason);
    if (tool != api::kAgentUiCommandTool) {
        return refused(api::kAgentPolicy, std::string(api::kAgentPolicy) + ": " + tool +
                                              " is not served here");
    }
    const std::string id = text_arg(args, "command");
    if (!api::agent_command_mapped(tool, id)) {
        return refused(kWordInvalidArguments,
                       id + " is not a view, window or tool command; the session's own tools edit it");
    }
    int32_t target = -1;
    const CommandSpec* spec = find_command(id);
    if (spec != nullptr && spec->target == CommandTarget::Track) {
        ToolResult refusal;
        if (!resolve_track_target(session_, text_arg(args, "target"), target, refusal)) return refusal;
    }
    return session_.command(tool, id, text_arg(args, "argument"), reason, target);
}

}  // namespace sonora::agent::ssp
