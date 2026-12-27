// SPDX-License-Identifier: GPL-3.0-or-later
//
// agent.command on the engine session, as FakeAgentSession runs it
// (ADR-0341 amended, 2026-11-21; ADR-0380): a command agent_command_held()
// names is held in every mode and profile for the operator's agent.approve,
// which checks again before it runs; a kAgentStagedCommands pair is staged
// in the job as the operations the host builds, so undo takes it back.
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "sonora/agent_session.h"
#include "sonora/api/agent_operator.h"

namespace sonora {

namespace {

bool starts_with(const std::string& text, const char* word) {
    return text.compare(0, std::char_traits<char>::length(word), word) == 0;
}

void drop_written(const std::string& path) {
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::remove(path, ec);   // already gone is as good
}

}  // namespace

// Outside the undo step and acted at once, as the key router acts, unless
// staged; the recording hold is check_agent_command()'s, the operator's
// hold agent_command_held()'s.
bool AgentSession::run_command(const std::string& arg, std::string& text) {
    api::AgentCommand c;
    if (!api::decode_agent_command(arg, c, text) || !session_matches(c.session, text)) return false;
    if (!api::check_agent_budget(budget_, usage_, 0, false, text)) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    // A Track id without its track, or a stray target on any other id, is
    // refused before the policy is asked, so nothing is held that cannot run.
    if (!api::check_agent_command_target(c.command, c.target, text)) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    const bool allowed =
        api::check_agent_command(profile_, mode_, c.tool, c.command, host_.recording(), text);
    const bool destructive = !allowed && starts_with(text, api::kAgentDestructive);
    if (!allowed && !destructive) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    // The engine, not the agent, says whether the act writes over a file.
    const bool hold =
        destructive &&
        api::agent_command_held(c.tool, c.command, host_.file_overwrites(c.command, c.argument));
    // A held save is the operator's to decide, never refused in its place.
    if (!hold && !api::check_agent_save(c.command, members_.size(), text)) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    ++usage_.calls;
    if (c.command == "edit.undo" || c.command == "edit.redo") return step_command(c, text);
    if (api::agent_command_staged(c.tool, c.command)) return stage_command(c, text);
    if (hold) {
        api::note_held_save(c, members_.size());
        return hold_command(std::move(c), text);
    }
    return ran_command(c, text);
}

// The host builds the operations on the staged copy; they meet the same
// checks as an agent.apply but the never-forged AddSource it minted. A file
// the host wrote for ops this refuses is removed: nothing refers to it.
bool AgentSession::stage_command(const api::AgentCommand& c, std::string& text) {
    AgentStagedOps built;
    std::string why;
    if (!host_.staged_command_ops(c, staged_, built, why)) {
        text = why;
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    api::AgentUsage before = usage_;
    --before.calls;   // this call was charged by run_command()
    if (!api::check_agent_budget(budget_, before, static_cast<uint32_t>(built.ops.size()), false,
                                 text)) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        drop_written(built.written);
        return false;
    }
    std::vector<std::string> lines;
    if (!stage(c.tool, c.reason, built.ops, true, built.covers, lines, text)) {
        drop_written(built.written);
        return false;
    }
    api::AgentCommandReply reply;
    reply.seq = seq_;
    reply.message = "staged";
    for (std::size_t i = 0; i < lines.size(); ++i) reply.message += (i == 0 ? ": " : "; ") + lines[i];
    text = api::encode_agent_command_reply(reply);
    return true;
}

// Never run here: only the operator's approve does. The reply stays Failed
// so an agent that ignores holds cannot take it for done.
bool AgentSession::hold_command(api::AgentCommand c, std::string& text) {
    audit(api::AgentVerdict::Staged, c.tool, c.reason, c.command);
    command_held_ = true;
    held_revision_ = host_.document().revision;
    held_command_ = std::move(c);
    set_state(api::AgentState::AwaitingReview, text);
    return false;
}

// Approval is a second check, not a pass: the take or the document may have
// moved while the command waited. Recording keeps it held (approve again
// after the take); any other refusal or a changed document drops it.
bool AgentSession::approve_command(std::string& text) {
    const api::AgentCommand& h = held_command_;
    std::string why;
    api::AgentUsage before = usage_;
    --before.calls;   // charged when it was held
    if (!api::check_agent_budget(budget_, before, 0, false, why) ||
        (!api::check_agent_command(profile_, mode_, h.tool, h.command, host_.recording(), why) &&
         !starts_with(why, api::kAgentDestructive))) {
        audit(api::AgentVerdict::Refused, "agent.approve", h.reason, why);
        text = why;
        if (!starts_with(why, api::kAgentRecording)) discard_held(why);
        return false;
    }
    if (host_.document().revision != held_revision_) {
        text = std::string(api::kAgentStale) + ": the session changed while " + h.command +
               " waited";
        audit(api::AgentVerdict::Refused, "agent.approve", h.reason, text);
        discard_held(text);
        return false;
    }
    const api::AgentCommand c = std::move(held_command_);
    command_held_ = false;
    held_command_ = {};
    const bool ok = ran_command(c, text);
    set_state(api::AgentState::Running, "");
    return ok;
}

void AgentSession::discard_held(const std::string& why) {
    command_held_ = false;
    held_command_ = {};
    set_state(api::AgentState::Running, why);
}

bool AgentSession::ran_command(const api::AgentCommand& c, std::string& text) {
    std::string message;
    if (!host_.run_command(c.command, c.argument, c.target, message)) {
        text = message;
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    audit(api::AgentVerdict::Ran, c.tool, c.reason, c.command);
    api::AgentCommandReply reply;
    reply.seq = seq_;
    reply.message = message;
    text = api::encode_agent_command_reply(reply);
    return true;
}

}  // namespace sonora
