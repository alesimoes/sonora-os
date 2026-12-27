// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_agent/agent_text.h"

#include <cstring>
#include <utility>
#include <vector>

namespace sonora::ui_agent {

const char* const kTrashText =
    "Files the agent deletes are moved to the session's trash folder. They are never erased "
    "from the disk, so you can put them back.";
const char* const kFullNotGranted =
    "Full control was not granted by this engine, so the agent stays on Careful. "
    "Full is granted when the engine is started with it.";
const char* const kChoiceUnsupported =
    "This engine is older than this window: it runs each job the way the agent asks.";
const char* const kRecordingHold =
    "Recording is running. The agent's changes are held and apply when you stop recording.";

namespace {

bool starts_with(const std::string& s, const char* prefix) {
    return s.compare(0, std::strlen(prefix), prefix) == 0;
}

}  // namespace

std::string plain_refusal(const std::string& t) {
    static const std::vector<std::pair<const char*, const char*>> kWords = {
        {api::kAgentStale, "The session changed while the agent worked. It is reading it again."},
        {api::kAgentRecording, kRecordingHold},
        {api::kAgentPolicy, "The engine refused that change because it is outside what the agent may do."},
        {api::kAgentBudget, "The agent used up the limits of this job. Apply or discard what it staged."},
        {api::kAgentToken, "The engine does not give this agent rights to change the session."},
        {api::kAgentBusy, "Another agent job is already open."},
        {api::kAgentNoSession, "There is no agent job open."},
        {api::kAgentAwaitingReview, "The job is waiting for your review."},
        {api::kAgentOperatorOnly, "Only you can approve or reject a job, from this panel."},
        {api::kAgentUnmeasured, "The agent has not measured the mix after its last change yet."},
        {api::kAgentDestructive,
         "Needs your approval: this action deletes something. Deleted files go to the session trash."},
    };
    for (const auto& [word, plain] : kWords) {
        if (starts_with(t, word)) return plain;
    }
    return t.empty() ? std::string("The engine refused, without saying why.") : t;
}

const char* phase_word(api::AgentState s) {
    switch (s) {
        case api::AgentState::Idle: return "No job";
        case api::AgentState::Running: return "Running";
        case api::AgentState::HeldRecording: return "Held until recording stops";
        case api::AgentState::Stale: return "Reading the session again";
        case api::AgentState::Done: return "Done";
        case api::AgentState::RolledBack: return "Discarded";
        case api::AgentState::AwaitingReview: return "Waiting for your review";
    }
    return "No job";
}

const char* verdict_word(api::AgentVerdict v) {
    switch (v) {
        case api::AgentVerdict::Staged: return "Staged";
        case api::AgentVerdict::Refused: return "Refused";
        case api::AgentVerdict::Note: return "Note";
        case api::AgentVerdict::Committed: return "Applied";
        case api::AgentVerdict::RolledBack: return "Rolled back";
        case api::AgentVerdict::Ran: return "Ran";
    }
    return "Staged";
}

const char* mode_word(bool review) { return review ? "Review first" : "Apply automatically"; }

const char* profile_word(api::AgentProfile p) {
    return p == api::AgentProfile::Full ? "Full" : "Careful";
}

const char* profile_explanation(api::AgentProfile p) {
    if (p == api::AgentProfile::Full) {
        return "Everything you can do, including transport, saving and bounce. "
               "In Review mode, anything that deletes asks you first.";
    }
    return "Mix changes only, inside safe limits: no transport, no files.";
}

}  // namespace sonora::ui_agent
