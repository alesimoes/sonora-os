// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply (spec 5.7): the proposal as ordinary insert operations, one undo
// step. Each step becomes an AddInsert carrying its values; all of them are
// the members of one Compound named "Tone Match: guitar", so Undo removes
// the whole chain and the strip is as it was. No new operation exists and
// nothing is hidden: the inserts are normal plugins with normal values.
//
// Refusals are explicit and nothing is half applied: a plugin the catalog
// does not have, a parameter the plugin does not have, a step that is not
// on the track, or too few free slots refuse the whole Apply.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/model/operations.h"

namespace sonora::ui_tone_match {

constexpr const char* kApplyLabel = "Tone Match: guitar";

struct ResolvedPlugin {
    model::PluginRef ref;
    std::vector<std::string> param_keys;  // the parameters the plugin has
};

// The engine's plugin catalog, seen from the window.
class PluginResolver {
public:
    virtual ~PluginResolver() = default;
    // The installed plugin behind a chain template id ("saturator"); false
    // with `why` when it is not installed here.
    virtual bool resolve(const std::string& plugin_id, ResolvedPlugin& out, std::string& why) = 0;
};

struct ApplyPlan {
    model::Compound compound;
    // What Apply cannot write and the operator must do by hand: a capture or
    // an IR file is the plugin's file state, not a parameter.
    std::vector<std::string> notes;
};

// `track` is the strip's id; `free_slots` its empty insert slots in order;
// `reserve_id` hands out the operations' ids, strictly increasing.
// `label` names the undo step ("Tone Match: kick" for the drum window).
bool build_apply_plan(const analyze::ChainProposal& chain, PluginResolver& resolver, model::Id track,
                      const std::vector<std::uint8_t>& free_slots, const std::function<model::Id()>& reserve_id,
                      ApplyPlan& out, std::string& why, const std::string& label = kApplyLabel);

// "Needs 4 free insert slots; this track has 2."
std::string not_enough_slots_text(std::size_t needed, std::size_t free);

}  // namespace sonora::ui_tone_match
