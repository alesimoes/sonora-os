// SPDX-License-Identifier: GPL-3.0-or-later
//
// AgentPanelModel::view(): every string and flag the window draws.
#include <string>

#include "sonora/api/agent_policy.h"
#include "sonora/ui_agent/agent_panel_model.h"
#include "sonora/ui_agent/agent_text.h"

namespace sonora::ui_agent {

std::string AgentPanelModel::budget_text() const {
    const api::AgentBudget b = api::agent_budget(job_profile_);
    return "Changes " + std::to_string(shown_ops()) + " of " + std::to_string(b.ops) + ", steps " +
           std::to_string(steps_) + " of " + std::to_string(b.calls);
}

AgentView AgentPanelModel::view() const {
    AgentView v;
    v.connected = job_open();
    const bool shown = session_ != 0;   // a job was seen since the window opened
    v.phase = phase_word(state_);
    const bool review = shown ? job_review_ || state_ == api::AgentState::AwaitingReview : review_;
    const api::AgentProfile profile = shown ? job_profile_ : profile_;
    v.mode = mode_word(review);
    v.profile = profile_word(profile);
    v.budget = shown ? budget_text() : std::string();

    v.status = std::string(v.connected ? "Agent connected" : "No agent job") + " | " + v.phase + " | " +
               v.mode + " | " + v.profile;
    if (shown) v.status += " | " + v.budget;

    v.full_selectable = full_granted_;
    v.full_chosen = profile_ == api::AgentProfile::Full;
    v.review_chosen = review_;
    v.choosers_enabled = !job_open();
    v.profile_note = full_granted_ ? profile_explanation(profile_)
                                   : std::string(profile_explanation(profile_)) + " " + kFullNotGranted;

    v.can_stop = job_open();
    v.can_approve = v.can_reject = state_ == api::AgentState::AwaitingReview;
    v.notice = notice_;
    v.result = result_;
    v.diff = diff_;
    v.audit = audit_;

    v.destructive = destructive_;
    v.needs_confirm = v.can_approve && !destructive_.empty();
    if (!destructive_.empty()) {
        v.destructive_text = std::to_string(destructive_.size()) +
                             (destructive_.size() == 1 ? " action deletes" : " actions delete") +
                             " something and waits for your approval. " + kTrashText;
    }
    v.approve_label = v.needs_confirm
                          ? "Approve, including " + std::to_string(destructive_.size()) +
                                (destructive_.size() == 1 ? " deletion" : " deletions")
                          : "Approve and apply";
    return v;
}

}  // namespace sonora::ui_agent
