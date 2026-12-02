// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit plan's part of the Phase 2 report block (design 18.8): the kit
// figures and each run-over's outcome. The rest of the block (drums,
// windows, beats, tempo map) is the drum analysis's (phase2_report).
#pragma once

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/phase2/kit_types.h"
#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks {

// SyncKitFigures from the plan that will be applied.
SyncKitFigures kit_report_figures(const KitPlan& plan);

// The contract's planner summary (phase2_types.h).
phase2::KitPlanSummary kit_plan_summary(const KitPlan& plan);

// Sets `outcome` ("fixed" or "too_close") on each of the block's run-overs
// that the plan resolved or left, matched by the later hit's frame within
// 2 ms; run-overs the plan did not resolve keep what the analysis wrote.
void kit_report_runovers(const KitPlan& plan, double rate, std::vector<SyncRunOver>& runovers);

// Both of the above into the report's block.
void kit_report(const KitPlan& plan, double rate, SyncPhase2& block);

}  // namespace sonora::analyze::synctracks
