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
    bool deferred = false;
    return command(from, r, text, deferred);
}

bool AgentSession::command(ClientId from, const api::CommandRequest& r, std::string& text,
                           bool& deferred) {
    deferred = false;
    if (!enabled()) {
        text = api::kAgentToken;
        return false;
    }
    if (r.command == api::kCommandAgentChoice) return choose(from, r.argument, text);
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
    const bool changes = r.command == api::kCommandAgentApply ||
                         r.command == api::kCommandAgentCommit ||
                         r.command == api::kCommandAgentMeasure ||
                         r.command == api::kCommandAgentCommand;
    if ((awaiting_review_ || command_held_) && changes) {
        text = api::kAgentAwaitingReview;
        return false;
    }
    // The render measures the staged copy as it was asked: nothing moves it
    // until the reply.
    if (measuring_ && changes) {
        text = std::string(api::kAgentBusy) + ": a measure render is running";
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
        if (command_held_) {
            text += (text.empty() ? "" : "\n") + api::agent_held_line(held_command_);
        }
        return true;
    }
    if (r.command == api::kCommandAgentMeasure) {
        deferred = start_measure(r, from, text);
        return deferred;
    }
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
    const bool ok = settle(r, text);
    end_orphan();
    return ok;
}

void AgentSession::end_orphan() {
    if (open_ && holder_gone_ && !held_ && !waits_for_operator()) kill("the agent left");
}

bool AgentSession::settle(const api::CommandRequest& r, std::string& text) {
    std::string session;
    if (!api::decode_agent_session(r.argument, session, text) || !session_matches(session, text)) {
        return false;
    }
    if (command_held_ && r.command == api::kCommandAgentApprove) return approve_command(text);
    if (command_held_ && r.command == api::kCommandAgentReject) {
        audit(api::AgentVerdict::Refused, "agent.reject", held_command_.reason,
              held_command_.command);
        discard_held("");
        text.clear();
        return true;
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
        if (waits_for_operator()) {
            text += ": agent:" + std::to_string(number_) + " waits for the operator's approval (" +
                    (command_held_ ? held_command_.tool : summary_) +
                    "); it is approved or rejected in the Mix Agent window";
        }
        return false;
    }
    if (!choice_admits(from, b, text)) return false;
    if (host_.recording()) {
        text = api::kAgentRecording;
        return false;
    }
    open_ = true;
    holder_ = from;
    holder_gone_ = false;
    ++number_;
    job_ = b.job;
    mode_ = choice_.mode.value_or(b.mode);
    profile_ = b.profile;
    budget_ = engine_agent_budget(profile_);
    awaiting_review_ = false;
    destructive_staged_ = false;
    command_held_ = false;
    held_command_ = {};
    base_ = host_.document();
    staged_ = base_;
    begin_revision_ = base_.revision;
    members_.clear();
    diff_.clear();
    removed_.clear();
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

void AgentSession::follow() {
    follow_measure();
    if (!held_ || host_.recording()) return;
    held_ = false;
    std::string ignored;
    finish_commit(ignored);
    end_orphan();
}

void AgentSession::kill(const std::string& why) {
    if (!open_) return;
    audit(api::AgentVerdict::RolledBack, "agent.kill", why, "");
    set_state(api::AgentState::RolledBack, why);
    close();
}

void AgentSession::client_gone(ClientId id) {
    if (!open_ || id != holder_) return;
    holder_gone_ = true;
    end_orphan();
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
    if (measuring_) {
        host_.cancel_measure();
        end_measure(false, std::string(api::kAgentNoSession) + ": the job ended during the render");
    }
    command_held_ = false;
    held_command_ = {};
    open_ = false;
    held_ = false;
    holder_ = 0;
    holder_gone_ = false;
    awaiting_review_ = false;
    destructive_staged_ = false;
    members_.clear();
    diff_.clear();
    removed_.clear();
    created_.clear();
}

}  // namespace sonora
