// SPDX-License-Identifier: GPL-3.0-or-later
//
// The panel's words, in one place. A refusal from the engine starts with one
// of api::kAgent* words; the operator reads plain language instead.
#pragma once

#include <string>

#include "sonora/api/agent_control.h"

namespace sonora::ui_agent {

// "agent: recording, held until transport stops" -> a sentence for the operator.
// An unknown refusal is shown as the engine wrote it, never dropped.
std::string plain_refusal(const std::string& engine_text);
const char* phase_word(api::AgentState s);
const char* verdict_word(api::AgentVerdict v);
const char* mode_word(bool review);
const char* profile_word(api::AgentProfile p);
const char* profile_explanation(api::AgentProfile p);

// Deleted files go to the session trash (ADR-0341 section 6); said wherever
// a destructive action is asked about.
extern const char* const kTrashText;
extern const char* const kFullNotGranted;
extern const char* const kRecordingHold;
extern const char* const kChoiceUnsupported;

}  // namespace sonora::ui_agent
