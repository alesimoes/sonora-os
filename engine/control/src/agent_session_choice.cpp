// SPDX-License-Identifier: GPL-3.0-or-later
//
// agent.choice on the engine session (ADR-0380 item 9): how the operator
// lets the next jobs run. The choice outlives a job, a session and the
// agent's process; the client that made one is the operator's, so begin()
// refuses to give that same client a job.
#include <string>

#include "sonora/agent_session.h"

namespace sonora {

bool AgentSession::choose(ClientId from, const std::string& arg, std::string& text) {
    if (!arg.empty()) {
        if (open_ && from == holder_) {
            text = api::kAgentOperatorOnly;
            return false;
        }
        api::AgentChoice c;
        if (!api::decode_agent_choice(arg, c, text)) return false;
        if (open_) {
            text = std::string(api::kAgentPolicy) + ": the choice cannot change while a job is open";
            return false;
        }
        if (c.profile == api::AgentProfile::Full && !grant_.full) {
            text = std::string(api::kAgentPolicy) + ": this launch grants the careful profile";
            return false;
        }
        if (c.mode) choice_.mode = c.mode;
        if (c.profile) choice_.profile = c.profile;
        choice_made_ = true;
        choice_from_ = from;
    }
    api::AgentChoiceState s;
    s.mode = choice_.mode;
    s.profile = choice_.profile.value_or(grant_.full ? api::AgentProfile::Full
                                                     : api::AgentProfile::Careful);
    s.full_granted = grant_.full;
    if (open_) {
        s.session = "agent:" + std::to_string(number_);
        s.job_mode = mode_;
        s.job_profile = profile_;
    }
    text = api::encode_agent_choice_state(s);
    return true;
}

bool AgentSession::choice_admits(ClientId from, const api::AgentBegin& b, std::string& text) const {
    if (choice_made_ && from == choice_from_) {
        text = std::string(api::kAgentOperatorOnly) + ": this client chose how the jobs run";
        return false;
    }
    if (b.profile == api::AgentProfile::Full && choice_.profile == api::AgentProfile::Careful) {
        text = std::string(api::kAgentPolicy) + ": the operator chose the careful profile";
        return false;
    }
    return true;
}

}  // namespace sonora
