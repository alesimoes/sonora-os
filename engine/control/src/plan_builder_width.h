// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder's width pass (ADR-0367): what each track's bound chain
// leaves, and the key width at its keyed insert, as the chain resolver
// decided them with api::chain_width. Control thread, after the layout;
// the audio thread only reads the integers.
#pragma once

#include <vector>

#include "sonora/plan_graph.h"
#include "sonora/playback_plan.h"

namespace sonora {

// PlanNode::out_channels is set by the layout from the binding; the track
// takes its chain's, so its fader, its post-chain sends and the state
// block see one width.
void apply_chain_widths(PlaybackPlan& plan, const std::vector<ChainBinding>& bindings);

// After add_key_edges(): a keyed chain's key is as wide as the chain at the
// keyed insert, when the resolver said so.
void apply_key_widths(PlaybackPlan& plan, const std::vector<ChainBinding>& bindings);

// PlanReport::track_stereo_out: per engine track, 1 where the plan widens it.
std::vector<uint8_t> stereo_out_tracks(const PlaybackPlan& plan, uint32_t engine_tracks);

}  // namespace sonora
