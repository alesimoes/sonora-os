// SPDX-License-Identifier: GPL-3.0-or-later
//
// The job the engine granted at agent.begin: which profile, mode and job
// the server's policy must enforce until the session ends. The engine
// decides the profile (the wire carries no grant, ADR-0341), so the policy
// learns it from the begin reply, never from the model or the command line.
#pragma once

#include "sonora/api/agent_control.h"

namespace sonora::agent::policy {

struct GrantedJob {
    api::AgentProfile profile = api::AgentProfile::Careful;
    api::AgentMode mode = api::AgentMode::Auto;
    api::AgentJob job = api::AgentJob::General;
    api::AgentBudget budget;   // the engine's, which may be lower than the profile's
};

class JobObserver {
public:
    virtual ~JobObserver() = default;
    virtual void job_began(const GrantedJob& job) = 0;
    // Committed, rolled back, or the engine forgot the session.
    virtual void job_ended() = 0;
};

}  // namespace sonora::agent::policy
