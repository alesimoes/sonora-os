// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan check of design 18.5, before a plan is offered: with the planned
// shifts no pair of consecutive kicks may be closer than before unless both
// end within the tolerance of the grid, and no new run-over (18.6) may
// appear. "Closer" counts only when the pair's gap also moves away from its
// grid interval: otherwise the kick after a fixed run-over (its gap was too
// long by the run-over's amount) would undo every fix. A move that would cause either is dropped (shift 0, KitWhy::
// dropped) and the check runs again until nothing changes.
#pragma once

#include "synctracks/phase2/kit_types.h"

namespace sonora::analyze::synctracks {

// 18.6's two definitions on positions `t` (frames) with their grid
// positions: a rushed kick pair, and a kick and a snare split apart.
bool kit_rushed(double t1, double t2, double g1, double g2, double rate);
bool kit_on_snare(double kick, double snare, double g_kick, double g_snare, double rate);

// Returns how many moves were dropped.
int kit_check_plan(const KitInput& in, const KitSettings& s, KitPlan& plan);

}  // namespace sonora::analyze::synctracks
