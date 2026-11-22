// SPDX-License-Identifier: GPL-3.0-or-later
//
// agent.measure on the engine session (E2): the host renders the staged
// copy on a worker; the session answers the request from follow() once the
// render ends, is refused, runs past kAgentMeasureLimitMs or the job ends.
// The document is never touched: only `staged_` is rendered.
#include <string>

#include "sonora/agent_session.h"

namespace sonora {

bool AgentSession::start_measure(const api::CommandRequest& r, ClientId from, std::string& text) {
    if (!api::check_agent_budget(budget_, usage_, 0, true, text)) return false;
    // Off the audio thread, but its reader and render hosts would take CPU
    // and disk from a live take: refused as a command is.
    if (host_.recording()) {
        text = api::kAgentRecording;
        audit(api::AgentVerdict::Refused, "agent.measure", "", text);
        return false;
    }
    if (!host_.start_measure(staged_, text)) return false;
    measuring_ = true;
    measure_from_ = from;
    measure_seq_ = r.seq;
    measure_started_ms_ = host_.now_ms();
    return true;
}

void AgentSession::follow_measure() {
    if (!measuring_) return;
    api::AgentMeasure m;
    std::string why;
    const AgentHost::MeasurePoll p = host_.poll_measure(m, why);
    if (p == AgentHost::MeasurePoll::Done) {
        // Charged as the fake charges it: a render that ran.
        ++usage_.calls;
        ++usage_.renders;
        measured_ = true;
        end_measure(true, api::encode_agent_measure(m));
        return;
    }
    if (p == AgentHost::MeasurePoll::Failed) {
        end_measure(false, why);
        return;
    }
    if (host_.now_ms() - measure_started_ms_ > kAgentMeasureLimitMs) {
        host_.cancel_measure();
        end_measure(false, std::string(api::kAgentPolicy) + ": the measure render took over " +
                               std::to_string(kAgentMeasureLimitMs / 1000) + " s");
    }
}

void AgentSession::end_measure(bool ok, const std::string& text) {
    measuring_ = false;
    host_.reply(measure_from_, measure_seq_, ok, text);
}

}  // namespace sonora
