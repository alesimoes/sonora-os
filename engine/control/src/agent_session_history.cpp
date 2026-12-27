// SPDX-License-Identifier: GPL-3.0-or-later
//
// edit.undo and edit.redo for the agent (ADR-0380 item 9). It steps back over
// its own last commit and nothing else: the undo history is the operator's,
// so the step is allowed only while the document is exactly what that commit
// left. History raises the revision on every edit, undo and redo, so an equal
// revision is that proof.
#include <string>

#include "sonora/agent_session.h"

namespace sonora {

void AgentSession::committed(bool undoable) {
    undo_revision_ = undoable ? host_.document().revision : 0;
    redo_revision_ = 0;
}

void AgentSession::forget_steps() {
    undo_revision_ = 0;
    redo_revision_ = 0;
}

bool AgentSession::step_command(const api::AgentCommand& c, std::string& text) {
    const bool undo = c.command == "edit.undo";
    const uint64_t at = undo ? undo_revision_ : redo_revision_;
    std::string why;
    if (!members_.empty()) {
        why = "commit or roll back the staged changes first";
    } else if (at == 0) {
        why = undo ? "no commit of this agent to undo (fader, pan, mute, send and plug-in "
                     "parameter changes are not in the undo history: set them back instead)"
                   : "no undo of this agent to redo";
    } else if (host_.document().revision != at) {
        why = "the session changed since, so the next step may be the operator's; only the "
              "operator can take it";
    }
    if (!why.empty()) {
        text = std::string(api::kAgentPolicy) + ": " + c.command + ": " + why;
        audit(api::AgentVerdict::Refused, c.tool, c.reason, text);
        return false;
    }
    if (!ran_command(c, text)) return false;
    const uint64_t now = host_.document().revision;
    undo_revision_ = undo ? 0 : now;
    redo_revision_ = undo ? now : 0;
    // The job goes on from the document as it now is.
    base_ = host_.document();
    staged_ = base_;
    measured_ = false;
    return true;
}

}  // namespace sonora
