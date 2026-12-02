// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit planner (design 18.5 to 18.7): from the drum analysis's view of
// the kit (KitInput) to one plan for every kit mic, and the kit's heads at
// their new positions for the rest of the pipeline.
//
// Order: e per hit and the scan (6.8 within min(50 ms, 0.45 spacing)); the
// preset's rule (Minimal by default); the run-overs (18.6: resolved, or
// "too close to separate" and left); the plan check (18.5: no kick pair
// closer than before unless in tolerance, no new run-over); then the
// pieces and joins on every mic, dropping a move whose join cannot be made.
#pragma once

#include <vector>

#include "synctracks/matching.h"
#include "synctracks/phase2/kit_types.h"

namespace sonora::analyze::synctracks {

// `members`: every kit mic's audio over the analysed span (the kit unit's
// render). With no members the joins are not planned (tests of the rules).
KitPlan plan_kit(const Members& members, const KitInput& in, const KitSettings& s);

// The rules only: shifts, reasons and run-over outcomes, no pieces or joins.
KitPlan plan_kit_shifts(const KitInput& in, const KitSettings& s);

// 18.7 step 2: the kit's onsets at their new positions, t' = t + d(t) with
// the plan's pieces; nothing is rendered or detected again. Foreign and
// beating onsets are no targets (4.2c), as onset_targets in the pipeline.
std::vector<Target> kit_moved_targets(const std::vector<Onset>& onsets, const KitPlan& plan);

}  // namespace sonora::analyze::synctracks
