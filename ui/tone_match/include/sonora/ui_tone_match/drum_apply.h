// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply for Tone Match Drum (spec 7.8): the fit as ordinary insert
// operations, one undo step each.
//   Apply               one "Tone Match Drum" insert carrying every
//                       non-Voice parameter of the plugin state, one
//                       Compound named "Tone Match Drum: kick" (or snare);
//   Apply native chain  the ADR-0311 natives in chain order, one Compound
//                       named "Tone Match Drum: kick (native chain)".
// Nothing is hidden and nothing is half applied: a plugin the catalog does
// not have, a parameter it does not have or too few free slots refuse the
// whole Apply, with the reason.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/tonematch_drum/plugin_state.h"
#include "sonora/ui_tone_match/tone_match_apply.h"

namespace sonora::ui_tone_match {

// The native plugin Apply writes (ADR-0325): the catalog's urn is
// "urn:sonora:native:" + this.
constexpr const char* kDrumPluginId = "tonematch_drum";
// The chain template of ADR-0311, in order: how many slots the native route needs.
constexpr std::size_t kNativeChainSteps = 6;

std::string drum_apply_label(tonematch_drum::DrumClass cls, bool native_chain);

// "No free insert slot on this track. Free one, then Apply."
std::string no_free_slot_text();

bool build_drum_apply_plan(const tonematch_drum::PluginState& state, PluginResolver& resolver, model::Id track,
                           const std::vector<std::uint8_t>& free_slots,
                           const std::function<model::Id()>& reserve_id, ApplyPlan& out, std::string& why);

bool build_native_chain_plan(const analyze::ChainProposal& chain, tonematch_drum::DrumClass cls,
                             PluginResolver& resolver, model::Id track,
                             const std::vector<std::uint8_t>& free_slots,
                             const std::function<model::Id()>& reserve_id, ApplyPlan& out, std::string& why);

}  // namespace sonora::ui_tone_match
