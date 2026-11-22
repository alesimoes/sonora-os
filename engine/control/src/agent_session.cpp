// SPDX-License-Identifier: GPL-3.0-or-later
//
// The agent session's commands and lifecycle; staging and the commit are
// agent_session_stage.cpp.
#include "sonora/agent_session.h"

#include <cstdlib>
#include <utility>

#include "sonora/model/session_file.h"

namespace sonora {

namespace {

uint64_t session_number(const std::string& s) {
    const std::string head = "agent:";
    if (s.compare(0, head.size(), head) != 0) return 0;
    return std::strtoull(s.c_str() + head.size(), nullptr, 10);
}

bool holder_only(const std::string& command) {
    return command == api::kCommandAgentApply || command == api::kCommandAgentCommit ||
           command == api::kCommandAgentCommand || command == api::kCommandAgentNote ||
           command == api::kCommandAgentMeasure;
}

}  // namespace

api::AgentBudget engine_agent_budget(api::AgentProfile profile) {
    api::AgentBudget b = api::agent_budget(profile);
    if (b.ops > model::kMaxCompoundMembers) b.ops = static_cast<uint32_t>(model::kMaxCompoundMembers);
    return b;
}

AgentSession::AgentSession(AgentHost& host, AgentGrant grant)
    : host_(host), grant_(std::move(grant)) {}

bool AgentSession::command(ClientId from, const api::CommandRequest& r, std::string& text) {
    if (!enabled()) {
        text = api::kAgentToken;
        return false;
    }
    if (r.command == api::kCommandAgentApprove || r.command == api::kCommandAgentReject) {
        // The holder is the agent: it never approves its own job.
        if (open_ && from == holder_) {
            text = api::kAgentOperatorOnly;
            return false;
        }
        return operator_command(r, text);
    }
    if (r.command == api::kCommandAgentBegin) return begin(from, r.argument, text);
    if (holder_only(r.command) && open_ && from != holder_) {
        text = api::kAgentToken;
        return false;
    }
    if (awaiting_review_ &&
        (r.command == api::kCommandAgentApply || r.command == api::kCommandAgentCommit ||
         r.command == api::kCommandAgentMeasure)) {
        text = api::kAgentAwaitingReview;
        return false;
    }
    if (r.command == api::kCommandAgentApply) return apply(r.argument, text);
    if (r.command == api::kCommandAgentCommand) return run_command(r.argument, text);
    if (r.command == api::kCommandAgentCommit) return commit(r.argument, text);
    if (r.command == api::kCommandAgentNote) {
        api::AgentNote n;
        if (!api::decode_agent_note(r.argument, n, text) || !session_matches(n.session, text)) {
            return false;
        }
        audit(api::AgentVerdict::Note, "agent.note", n.text, "");
        text.clear();
        return true;
    }
    std::string session;
    if (!api::decode_agent_session(r.argument, session, text) || !session_matches(session, text)) {
        return false;
    }
    if (r.command == api::kCommandAgentRead) {
        model::WriteInfo info;
        info.written_by = "sonora-engine agent session";
        std::string why;
        if (model::serialize(staged_, info, text, why)) return true;
        text = why;
        return false;
    }
    if (r.command == api::kCommandAgentDiff) {
        text.clear();
        for (const std::string& d : diff_) text += (text.empty() ? "" : "\n") + ("diff\t" + d);
        return true;
    }
    if (r.command == api::kCommandAgentMeasure) return measure(text);
    if (r.command == api::kCommandAgentRollback) {
        // From the holder, the agent's own discard; from anyone else, the
        // operator's kill switch. Either way nothing reaches the document.
        audit(api::AgentVerdict::RolledBack, "agent.rollback", "", "");
        set_state(api::AgentState::RolledBack, "");
        close();
        text.clear();
        return true;
    }
    text = "agent: unknown command " + r.command;
    return false;
}

bool AgentSession::operator_command(const api::CommandRequest& r, std::string& text) {
    std::string session;
    if (!api::decode_agent_session(r.argument, session, text) || !session_matches(session, text)) {
        return false;
    }
    if (!awaiting_review_) {
        text = std::string(api::kAgentNoSession) + ": nothing awaits review";
        return false;
    }
    awaiting_review_ = false;
    if (r.command == api::kCommandAgentApprove) return commit_now(text);
    audit(api::AgentVerdict::RolledBack, "agent.reject", "", "");
    set_state(api::AgentState::RolledBack, "");
    close();
    text.clear();
    return true;
}

bool AgentSession::begin(ClientId from, const std::string& arg, std::string& text) {
    api::AgentBegin b;
    if (!api::decode_agent_begin(arg, b, text)) return false;
    // The token is compared, never echoed: no refusal or audit carries it.
    if (b.token != grant_.token) {
        text = api::kAgentToken;
        return false;
    }
    if (b.profile == api::AgentProfile::Full && !grant_.full) {
        text = std::string(api::kAgentPolicy) + ": this token grants the careful profile";
        return false;
    }
    if (open_) {
        text = api::kAgentBusy;
        return false;
    }
    if (host_.recording()) {
        text = api::kAgentRecording;
        return false;
    }
    open_ = true;
    holder_ = from;
    ++number_;
    job_ = b.job;
    mode_ = b.mode;
    profile_ = b.profile;
    budget_ = engine_agent_budget(profile_);
    awaiting_review_ = false;
    base_ = host_.document();
    staged_ = base_;
    members_.clear();
    diff_.clear();
    created_.clear();
    usage_ = {};
    measured_ = false;
    held_ = false;
    api::AgentBeginReply reply;
    reply.session = "agent:" + std::to_string(number_);
    reply.base_revision = base_.revision;
    reply.budget = budget_;
    text = api::encode_agent_begin_reply(reply);
    set_state(api::AgentState::Running, "");
    return true;
}

// Outside the undo step and acted at once, as the key router acts; the
// recording hold and Review's approval are check_agent_command()'s.
bool AgentSession::run_command(const std::string& arg, std::string& text) {
    api::AgentCommand c;
    if (!api::decode_agent_command(arg, c, text) || !session_matches(c.session, text)) return false;
    if (!api::check_agent_budget(budget_, usage_, 0, false, text) ||
        !api::check_agent_command(profile_, mode_, c.tool, c.command, host_.recording(), text)) {
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    ++usage_.calls;
    std::string message;
    if (!host_.run_command(c.command, c.argument, message)) {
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

bool AgentSession::measure(std::string& text) {
    if (!api::check_agent_budget(budget_, usage_, 0, true, text)) return false;
    api::AgentMeasure m;
    std::string why;
    if (!host_.measure(staged_, m, why)) {
        text = why;
        return false;
    }
    ++usage_.calls;
    ++usage_.renders;
    measured_ = true;
    text = api::encode_agent_measure(m);
    return true;
}

void AgentSession::follow() {
    if (!held_ || host_.recording()) return;
    held_ = false;
    std::string ignored;
    finish_commit(ignored);
}

void AgentSession::kill(const std::string& why) {
    if (!open_) return;
    audit(api::AgentVerdict::RolledBack, "agent.kill", why, "");
    set_state(api::AgentState::RolledBack, why);
    close();
}

void AgentSession::client_gone(ClientId id) {
    if (open_ && id == holder_ && !held_ && !awaiting_review_) kill("the agent left");
}

bool AgentSession::session_matches(const std::string& session, std::string& text) const {
    if (open_ && session_number(session) == number_) return true;
    text = api::kAgentNoSession;
    return false;
}

void AgentSession::audit(api::AgentVerdict verdict, const std::string& tool,
                         const std::string& reason, const std::string& op) {
    api::AgentAudit a;
    a.session = number_;
    a.seq = ++seq_;
    a.verdict = verdict;
    a.tool = tool;
    a.reason = reason;
    a.op = op;
    host_.post(api::to_event(a));
}

void AgentSession::set_state(api::AgentState s, const std::string& text) {
    state_ = s;
    host_.post(api::agent_state_event(number_, s, static_cast<uint32_t>(members_.size()), text));
}

void AgentSession::close() {
    open_ = false;
    held_ = false;
    holder_ = 0;
    awaiting_review_ = false;
    members_.clear();
    diff_.clear();
    created_.clear();
}

}  // namespace sonora
