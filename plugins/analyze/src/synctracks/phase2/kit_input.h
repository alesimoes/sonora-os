// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit planner's view of the Phase 2 drum analysis (phase2_types.h,
// design 18.1 to 18.6): each backbone hit tied to the kit unit's pooled
// onset it is, and to the grid position it belongs to (the nearest
// sixteenth of g, which is the nearest beat for a hit near one, 18.5).
#pragma once

#include <memory>
#include <vector>

#include "synctracks/phase2/kit_stage.h"
#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks {

// Backbone hits (kicks and snares, not secondary) with a pooled onset
// within 10 ms; the windows (s_j: the analysis's scatter, which the
// contract gives once for the song); the run-overs mapped to hit indices.
KitInput kit_input_from(const phase2::DrumAnalysis& a, const std::vector<Onset>& onsets, double rate);

// The product's KitAnalysis: runs phase2::analyze_drums on the kit's mics
// (one DrumTrackInput per kit track) and keeps the analysis in `keep` for
// the report. `sync` is the pass's v1 settings, as analyze_drums takes them.
KitAnalysis drum_kit_analysis(std::shared_ptr<const SyncSettings> sync, phase2::Phase2Settings settings,
                              std::shared_ptr<phase2::DrumAnalysis> keep);

}  // namespace sonora::analyze::synctracks
