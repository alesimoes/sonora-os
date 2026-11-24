// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drum chain's cards (docs/design/tone-match-drum.md section 5): the
// baseline's six native stages, gate, pre EQ, transient shaper, compressor,
// saturator and post EQ, each with its readouts. The cells of a stage are
// build_sections() over the kick or snare profile, as the guitar chain's.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/ui_tone_match/tone_match_chain.h"

namespace sonora::ui_tone_match {

// "Gate", "Pre EQ", "Transient", "Compressor", "Saturator", "Post EQ". The
// first eq of the chain is the pre EQ, any later one the post EQ.
std::string drum_step_role(const analyze::ChainProposal& p, std::size_t index);

// One card per step, never a ghost (a drum chain has no optional stage).
std::vector<CardView> build_drum_cards(const analyze::ChainProposal& p, const std::vector<std::string>& edited);

// The undo step's name: "Tone Match: kick" / "Tone Match: snare".
std::string drum_apply_label(analyze::InstrumentClass cls);

}  // namespace sonora::ui_tone_match
