// SPDX-License-Identifier: GPL-3.0-or-later
//
// agent.command on the engine session, as FakeAgentSession runs it
// (ADR-0341 amended, 2026-11-21): a destructive command is held in every
// mode and profile for the operator's agent.approve, which checks again
// before it runs.
#include <string>
#include <utility>

#include "sonora/agent_session.h"

namespace sonora {

namespace {

bool starts_with(const std::string& text, const char* word) {
    return text.compare(0, std::char_traits<char>::length(word), word) == 0;
}

}  // namespace

// Outside the undo step and acted at once, as the key router acts; the
// recording hold and the destructive hold are check_agent_command()'s.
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
    const bool hold = !allowed && starts_with(text, api::kAgentDestructive);
    if (!allowed && !hold) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    ++usage_.calls;
    if (hold) return hold_command(std::move(c), text);
    return ran_command(c, text);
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
