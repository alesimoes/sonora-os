// SPDX-License-Identifier: GPL-3.0-or-later
//
// Refusal words the model sees. They mirror kAgentPolicy, kAgentBudget,
// kAgentStale and kAgentRecording of contracts/api agent_control.h
// (ADR-0337, contract C1; text copied from its branch). When that header
// is on main the server takes them from it and these definitions go.
#pragma once

namespace sonora::agent::policy {

inline constexpr const char* kWordPolicy = "agent: refused by policy";
inline constexpr const char* kWordBudget = "agent: job budget spent";
inline constexpr const char* kWordStale = "agent: session changed, read it again";
inline constexpr const char* kWordRecording = "agent: recording, held until transport stops";
// The engine lacks the agent.control capability (hello gate).
inline constexpr const char* kWordEngineTooOld = "engine-too-old";

}  // namespace sonora::agent::policy
