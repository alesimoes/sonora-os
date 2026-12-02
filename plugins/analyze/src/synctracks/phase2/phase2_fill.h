// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fills the report's Phase 2 block (analyze::SyncPhase2, design 18.8; the
// writer and the strict reader are sync_report_phase2.cpp) from the drum
// analysis. The kit figures and the run-overs' "fixed" outcomes are the
// planner's (kit_report.h) and are laid over this afterwards.
#pragma once

#include <vector>

#include "sonora/analyze/sync_tracks_phase2.h"
#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks::phase2 {

// One entry per window with a tempo at its first bar line, equal (float)
// neighbours merged (18.4), and always an entry at frame 0 (the lead-in bar
// when the first window starts later; the format needs it).
std::vector<TempoEntry> proposed_tempo_entries(const DrumAnalysis& a, int meter);

// The beat frames the written map gives (18.4: the targets are the map's
// own beats, whole-frame `at`, float bpm), one per grid beat.
std::vector<double> map_beats(const DrumAnalysis& a, const std::vector<TempoEntry>& entries);

// Everything but `kit`: drums, windows, beats (the map's when
// `tempo_written`), run-overs (outcome "too_close", or "detected" until
// the planner sets "fixed"), tempo_map.
SyncPhase2 phase2_block(const DrumAnalysis& a, int meter, bool tempo_written);

}  // namespace sonora::analyze::synctracks::phase2
