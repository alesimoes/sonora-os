// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply (spec 5.7): the proposal as ordinary insert operations, one undo step
// per scope. Each step becomes an AddInsert carrying its values, in the first
// free slots of its strip, after what the strip already holds; all of them
// are the members of one Compound named "Mix Balance: <target>", so Undo
// removes every insert and the strips are as they were. The operator's own
// plugins are never removed or edited and no new operation exists.
//
// Refusals are explicit and nothing is half applied: a plugin the catalog
// does not have, a parameter it does not have, a strip that is not in the
// session or has too few free slots refuse the whole scope.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_proposal.h"
#include "sonora/model/operations.h"
#include "sonora/ui_mix_balance/mix_balance_view.h"
#include "sonora/ui_tone_match/tone_match_apply.h"

namespace sonora::ui_mix_balance {

using ui_tone_match::PluginResolver;
using ui_tone_match::ResolvedPlugin;

struct StripSlots {
    model::Id op_id = 0;
    std::string name;
    // A native plugin is stereo; a mono strip takes its "-mono" twin, or the
    // engine refuses the insert (2 in, 2 out on 1 channel).
    std::uint16_t channels = 2;
    std::vector<std::uint8_t> free;  // the empty insert slots, in order
};
// "bus" is the mix bus (the Master's chain); anything else is a track id.
using StripLookup = std::function<bool(const std::string& strip, StripSlots& out)>;

// "Mix Balance: Rock", "Mix Balance: reference".
std::string apply_label(const std::string& target);
// "Rock", "Hip-hop", "reference".
std::string target_label(const std::string& target);

// "Needs 2 free insert slots on Bus; it has 1."
std::string slots_text(std::size_t needed, const std::string& strip_name, std::size_t free);

// The first strip of `scope` without room, as that sentence; empty when all fit.
std::string slots_shortfall(const analyze::MixBalanceProposal& p, Scope scope, const StripLookup& strips);
bool scope_has_steps(const analyze::MixBalanceProposal& p, Scope scope);

bool build_mix_apply(const analyze::MixBalanceProposal& p, Scope scope, const std::string& label,
                     PluginResolver& resolver, const StripLookup& strips,
                     const std::function<model::Id()>& reserve_id, model::Compound& out, std::string& why);

}  // namespace sonora::ui_mix_balance
