// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_agent/agent_panel_model.h"

#include <algorithm>
#include <cstring>

#include "sonora/api/agent_policy.h"
#include "sonora/ui_agent/agent_text.h"

namespace sonora::ui_agent {

namespace {

// Rows older than this fall off the front: the engine keeps the whole audit
// (ADR-0338 section 8), the panel shows the latest.
constexpr std::size_t kMaxAuditRows = 500;

std::string session_arg(uint64_t number) {
    return api::encode_agent_session("agent:" + std::to_string(number));
}

bool starts_with(const std::string& s, const char* prefix) {
    return s.compare(0, std::strlen(prefix), prefix) == 0;
}

}  // namespace

// A staged call raises no state event, so the audit's Staged rows count too.
uint32_t AgentPanelModel::shown_ops() const { return std::max(staged_, staged_rows_); }

bool AgentPanelModel::job_open() const {
    return state_ == api::AgentState::Running || state_ == api::AgentState::HeldRecording ||
           state_ == api::AgentState::Stale || state_ == api::AgentState::AwaitingReview;
}

void AgentPanelModel::set_full_granted(bool granted) {
    full_granted_ = granted;
    if (!granted && profile_ == api::AgentProfile::Full) profile_ = api::AgentProfile::Careful;
}

void AgentPanelModel::open() {
    review_ = false;
    profile_ = api::AgentProfile::Careful;
    session_ = 0;
    state_ = api::AgentState::Idle;
    staged_ = steps_ = staged_rows_ = 0;
    stop_requested_ = false;
    notice_.clear();
    result_.clear();
    diff_.clear();
    destructive_.clear();
    audit_.clear();
}

void AgentPanelModel::set_review(bool review) {
    if (job_open()) {
        notice_ = "The mode cannot change while a job is open.";
        return;
    }
    send_choice({review ? api::AgentMode::Review : api::AgentMode::Auto, std::nullopt});
}

void AgentPanelModel::request_profile(api::AgentProfile p) {
    if (job_open()) {
        notice_ = "The profile cannot change while a job is open.";
        return;
    }
    if (p == api::AgentProfile::Full && !full_granted_) {
        notice_ = kFullNotGranted;
        profile_ = api::AgentProfile::Careful;
        return;
    }
    send_choice({std::nullopt, p});
}

void AgentPanelModel::query_choice() {
    if (link_ != nullptr && choice_supported_) link_->send(api::kCommandAgentChoice, "");
}

void AgentPanelModel::send_choice(const api::AgentChoice& c) {
    if (!choice_supported_) {
        notice_ = kChoiceUnsupported;
        return;
    }
    notice_.clear();
    if (link_ != nullptr) link_->send(api::kCommandAgentChoice, api::encode_agent_choice(c));
}

// The engine's answer, to a question or to a choice: what it will really do.
void AgentPanelModel::adopt_choice(const std::string& text) {
    api::AgentChoiceState s;
    std::string why;
    if (!api::decode_agent_choice_state(text, s, why)) {
        notice_ = "The engine sent an agent message this panel cannot read: " + why;
        return;
    }
    full_granted_ = s.full_granted;
    review_ = s.mode == api::AgentMode::Review;
    profile_ = s.profile;
    // The job may run otherwise than the choice: Auto or Review as the agent
    // asked when the operator chose none, Careful under a Full ceiling.
    if (session_ != 0 && s.session == "agent:" + std::to_string(session_)) {
        job_review_ = s.job_mode == api::AgentMode::Review;
        job_profile_ = s.job_profile;
    }
}

void AgentPanelModel::send(const char* command) {
    if (link_ != nullptr) link_->send(command, session_arg(session_));
}

void AgentPanelModel::request_diff() { send(api::kCommandAgentDiff); }

void AgentPanelModel::begin_session(uint64_t number) {
    session_ = number;
    // The first event of a job may already be the one it waits in, and an
    // equal state would be taken for no news.
    state_ = api::AgentState::Idle;
    job_review_ = review_;
    job_profile_ = profile_;
    staged_ = steps_ = staged_rows_ = 0;
    stop_requested_ = false;
    notice_.clear();
    result_.clear();
    diff_.clear();
    destructive_.clear();
    audit_.clear();
}

void AgentPanelModel::on_event(const api::EngineEvent& e) {
    if (e.kind != api::EventKind::AgentState && e.kind != api::EventKind::AgentAudit) return;
    const std::string problem = api::agent_event_problem(e);
    if (!problem.empty()) {
        // Never swallowed: a panel that ignores what it cannot read would show
        // a quiet job that is not quiet.
        notice_ = "The engine sent an agent message this panel cannot read: " + problem;
        return;
    }
    const bool new_job = e.insert != session_;
    if (new_job) begin_session(e.insert);
    if (e.kind == api::EventKind::AgentState) {
        on_state(e);
    } else {
        on_audit(e);
    }
    if (new_job) query_choice();
}

void AgentPanelModel::on_state(const api::EngineEvent& e) {
    const auto next = static_cast<api::AgentState>(e.flags);
    staged_ = static_cast<uint32_t>(e.frame);
    if (next == state_) return;
    const api::AgentState previous = state_;
    state_ = next;
    notice_.clear();
    switch (next) {
        case api::AgentState::HeldRecording: notice_ = kRecordingHold; break;
        case api::AgentState::Stale: notice_ = plain_refusal(api::kAgentStale); break;
        case api::AgentState::AwaitingReview: request_diff(); break;
        case api::AgentState::Done:
            // The event's text is the agent's own summary: the label is ours.
            result_ = api::agent_commit_label(shown_ops());
            if (!e.text.empty()) result_ += ": " + e.text;
            diff_.clear();
            destructive_.clear();
            break;
        case api::AgentState::RolledBack:
            if (!stop_requested_ && !e.text.empty()) {
                result_ = "The job ended: " + e.text + ". What was not applied yet is discarded.";
            } else {
                result_ = stop_requested_ ? "Stopped. Nothing from this job was applied."
                                          : "Discarded. Nothing from this job was applied.";
            }
            diff_.clear();
            destructive_.clear();
            break;
        case api::AgentState::Running:
            // Back from a held command: the approve or reject settled it.
            if (previous == api::AgentState::AwaitingReview) destructive_.clear();
            break;
        case api::AgentState::Idle: break;
    }
}

void AgentPanelModel::on_audit(const api::EngineEvent& e) {
    api::AgentAudit a;
    std::string why;
    if (!api::agent_audit_from_event(e, a, why)) return;
    AuditRow row;
    row.seq = a.seq;
    row.verdict = verdict_word(a.verdict);
    row.tool = a.tool;
    row.reason = a.reason;
    row.refused = a.verdict == api::AgentVerdict::Refused;
    row.text = row.refused ? plain_refusal(a.op) : a.op;
    if (a.verdict != api::AgentVerdict::Note) ++steps_;
    if (a.verdict == api::AgentVerdict::Staged) ++staged_rows_;
    // ADR-0341 C3: the engine holds a destructive command (a Staged row
    // naming it) instead of refusing it; the approve that runs it must still
    // name the trash first.
    if (a.verdict == api::AgentVerdict::Staged && api::agent_command_destructive(a.op)) {
        destructive_.push_back(a.tool + (a.reason.empty() ? "" : ": " + a.reason));
    }
    if (row.refused) {
        if (starts_with(a.op, api::kAgentDestructive)) {
            destructive_.push_back(a.tool + (a.reason.empty() ? "" : ": " + a.reason));
        } else if (starts_with(a.op, api::kAgentBudget) || starts_with(a.op, api::kAgentRecording)) {
            notice_ = row.text;
        }
    }
    audit_.push_back(std::move(row));
    if (audit_.size() > kMaxAuditRows) audit_.erase(audit_.begin());
}

void AgentPanelModel::parse_diff(const std::string& text) {
    diff_.clear();
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        if (line.compare(0, 5, "diff\t") == 0) diff_.push_back(line.substr(5));
        // Held before this interface saw the job, so no audit named it.
        if (starts_with(line, api::kAgentHeldLine) && destructive_.empty() &&
            state_ == api::AgentState::AwaitingReview) {
            destructive_.push_back(line.substr(std::strlen(api::kAgentHeldLine)));
        }
        at = end + 1;
    }
}

void AgentPanelModel::on_reply(const std::string& command, bool ok, const std::string& text) {
    if (!ok) {
        notice_ = plain_refusal(text);
        return;
    }
    if (command == api::kCommandAgentDiff) {
        parse_diff(text);
    } else if (command == api::kCommandAgentChoice) {
        adopt_choice(text);
    } else if (command == api::kCommandAgentApprove) {
        api::AgentCommitReply r;
        std::string why;
        if (api::decode_agent_commit_reply(text, r, why) && r.held) notice_ = kRecordingHold;
    }
}

void AgentPanelModel::approve(bool confirmed) {
    if (state_ != api::AgentState::AwaitingReview) return;
    if (!destructive_.empty() && !confirmed) {
        notice_ = view().destructive_text;
        return;
    }
    notice_.clear();
    send(api::kCommandAgentApprove);
}

void AgentPanelModel::reject() {
    if (state_ != api::AgentState::AwaitingReview) return;
    send(api::kCommandAgentReject);
}

void AgentPanelModel::stop() {
    if (!job_open()) return;
    stop_requested_ = true;
    if (stopper_) stopper_();
    send(state_ == api::AgentState::AwaitingReview ? api::kCommandAgentReject
                                                    : api::kCommandAgentRollback);
}

}  // namespace sonora::ui_agent
