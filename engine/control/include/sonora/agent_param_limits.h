// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0338 §3: "plug-in parameter ranges are mapped by the engine from the
// catalogue descriptor (unit, hints)". A SetInsertParams the agent stages is
// checked value by value against the AgentLimit its descriptor maps to:
//   - an EQ band's gain: unit dB and a curve_source (it shapes the response
//     curve) -> EqGain, MasterEqGain on the Master's chain;
//   - unit dB named make-up -> MakeupGain;
//   - unit dBTP, or dB named ceiling -> LimiterCeiling;
//   - unit % named wet or mix -> InsertWet, ReturnWet on a return's chain.
// Anything else is held to the descriptor's own min..max; non-finite values
// are refused. Only LV2 values are plain (ADR-0012 §5.2): a VST3 value is
// normalised and its plain range is not in the descriptor, so a VST3
// parameter is held to 0..1 and no unit limit applies to it.
#pragma once

#include <string>

#include "sonora/api/agent_policy.h"
#include "sonora/api/messages.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

enum class InsertOwner { Track, Return, Master, Unknown };

// The limit `p` maps to on a chain of `owner`; false when none does.
bool agent_param_limit(const api::PluginParam& p, InsertOwner owner, api::AgentLimit& out);

// Where insert `id` is in `s`, with its plug-in; null when nowhere.
const model::Insert* find_agent_insert(const model::Snapshot& s, model::Id id, InsertOwner& owner);

// `info` null: the catalogue does not know the plug-in, and only finiteness
// is checked (apply() and the host's own clamp judge the rest).
bool check_agent_params(api::AgentProfile profile, const model::SetInsertParams& op,
                        InsertOwner owner, model::PluginFormat format,
                        const api::PluginInfo* info, std::string& why);

}  // namespace sonora
