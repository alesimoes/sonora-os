// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator's Mix Agent window asks the engine besides approve and
// reject (api/agent_control.h; ADR-0380 item 9):
//
//   Command "agent.choice"  how the next jobs run. An empty argument only
//                           asks; else encode_agent_choice(). Ok either way:
//                           encode_agent_choice_state(). Refused to the
//                           client holding agent rights (kAgentOperatorOnly)
//                           and, when it sets, while a job is open.
//
// The choice is the operator's and stands for the engine's life: `mode`
// replaces the one agent.begin asks for; `profile` is a ceiling: Careful
// refuses a begin that asks for Full (kAgentPolicy, and the tool server
// begins again as Careful), Full never raises a job that asked for Careful.
// It changes no hold: ADR-0348's region edits and the file acts of ADR-0380
// wait for the operator whatever the mode.
//
// No protocol bump: the command is new and Hello lists it, so a client
// asks only an engine that has it.
//
// Also here: the line agent.diff answers for a command held for the
// operator, so a window opened after the hold can say what it approves.
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "sonora/api/agent_control.h"

namespace sonora::api {

inline constexpr const char* kCommandAgentChoice = "agent.choice";

// What is not named stays as it was.
struct AgentChoice {
    std::optional<AgentMode> mode;
    std::optional<AgentProfile> profile;
    bool operator==(const AgentChoice& o) const { return mode == o.mode && profile == o.profile; }
};

struct AgentChoiceState {
    // Empty until the operator chooses: each job runs in the mode it asks for.
    std::optional<AgentMode> mode;
    AgentProfile profile = AgentProfile::Careful;   // the ceiling in force
    bool full_granted = false;                      // the launch grants Full
    // The open job and what it really runs with; empty when none is open.
    std::string session;
    AgentMode job_mode = AgentMode::Auto;
    AgentProfile job_profile = AgentProfile::Careful;
    bool operator==(const AgentChoiceState& o) const {
        return mode == o.mode && profile == o.profile && full_granted == o.full_granted &&
               session == o.session && job_mode == o.job_mode && job_profile == o.job_profile;
    }
};

std::string encode_agent_choice(const AgentChoice& v);
bool decode_agent_choice(const std::string& text, AgentChoice& out, std::string& why);
std::string encode_agent_choice_state(const AgentChoiceState& v);
bool decode_agent_choice_state(const std::string& text, AgentChoiceState& out, std::string& why);

// One line of agent.diff's reply, beside its "diff\t<line>" lines:
// "held\t<tool>: <reason> (<argument>)".
inline constexpr const char* kAgentHeldLine = "held\t";
std::string agent_held_line(const AgentCommand& c);
// Adds to a held save's reason that it leaves out the job's `staged` changes,
// so the audit and the held line tell the operator before the approval. Any
// other command, or a save with nothing staged, is left as it is.
void note_held_save(AgentCommand& c, std::size_t staged);

}  // namespace sonora::api
