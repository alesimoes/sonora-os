// SPDX-License-Identifier: GPL-3.0-or-later
//
// Refusal words. The engine's and the policy's come from the contract
// (kAgent* in api/agent_control.h); only the server's own two are here:
// they are not engine refusals, so the contract does not name them.
#pragma once

#include <cstring>
#include <string>

#include "sonora/api/agent_control.h"

namespace sonora::agent::ssp {

// The engine lacks the agent.control capability, or is not running (hello
// gate).
inline constexpr const char* kWordEngineTooOld = "engine-too-old";
// The arguments fail the tool's schema.
inline constexpr const char* kWordInvalidArguments = "invalid-arguments";
// The connection to the engine dropped during a call.
inline constexpr const char* kWordEngineLost = "engine-lost";

// The kAgent* word a refusal text starts with, so the model gets the same
// word whether the server or the engine refused. A text with no known word
// (a model validation failure in the engine) is the policy's.
inline const char* refusal_word(const std::string& text) {
    for (const char* w : {api::kAgentStale, api::kAgentRecording, api::kAgentPolicy,
                          api::kAgentBudget, api::kAgentToken, api::kAgentBusy,
                          api::kAgentNoSession, api::kAgentAwaitingReview,
                          api::kAgentOperatorOnly, api::kAgentUnmeasured,
                          api::kAgentDestructive}) {
        if (text.compare(0, std::strlen(w), w) == 0) return w;
    }
    return api::kAgentPolicy;
}

}  // namespace sonora::agent::ssp
