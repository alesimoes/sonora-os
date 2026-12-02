// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit's planned shifts as pieces and joins (design 18.5, 18.6; joins
// section 7 as built). A piece starts at a moved head and runs to the next
// backbone head, so a moved hit never drags its neighbours; hats, ghost
// notes and cymbals between heads ride with their piece. Every join is
// planned once for the whole kit with plan_join over every mic (7.5: one J,
// L and shape; the gate of 7.6 on each mic, the overheads included), so the
// mics keep their phase (I2).
//
// Pieces never overlap on the kit's timeline, so two kick bodies are never
// summed: a kick moved later repeats up to D of the tail before it, a kick
// moved earlier truncates that tail with the S-curve, and the join lies
// after the earlier hit's `end` and before the later one's `start`, so no
// attack is doubled or cut (18.6).
//
// Unlike a v1 unit, a join that cannot be made does not merge its pieces
// (that would move unmoved hits): the move is dropped and counted.
#pragma once

#include "synctracks/phase2/kit_types.h"
#include "sonora/analyze/sync_tracks_report.h"

namespace sonora::analyze::synctracks {

// The pieces the hits' shifts call for; the first piece starts at frame 0
// with shift 0.
std::vector<Piece> kit_pieces(const KitInput& in, const KitPlan& plan);

// Plans every join on `members` (every kit mic), dropping the moves whose
// joins fail or whose piece is shorter than min_piece_ms, until all pass.
// Fills plan.pieces, plan.joins and the join figures.
void kit_plan_joins(const Members& members, const KitInput& in, const KitSettings& s, KitPlan& plan);

// The plan as the kit unit's segments and joins; `applied` is false (with
// the reason) when nothing moves.
void kit_to_unit(const KitPlan& plan, SyncUnit& u);

}  // namespace sonora::analyze::synctracks
