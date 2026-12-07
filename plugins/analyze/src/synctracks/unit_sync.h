// SPDX-License-Identifier: GPL-3.0-or-later
//
// One unit against its target, from onsets to the report's segments and
// joins (design 6 and 7; section 10 for confidence and the vetoes). The
// order: too few notes, a whole-part offset beyond the span, matching, the
// rhythm veto, the fit, the joins (a join that cannot be made merges its
// two pieces and is counted), then the improvement test (I10) and the
// confidence. Every unit left alone carries the reason shown to the
// operator.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/copy_rule.h"
#include "synctracks/fit.h"
#include "synctracks/guitar_rules.h"
#include "synctracks/joins.h"
#include "synctracks/matching.h"
#include "synctracks/phase2/kit_return.h"

namespace sonora::analyze::synctracks {

struct UnitSettings {
    double rate = 48000.0;
    double max_lag = 0.0;  // frames: the whole-unit constant lag span
    double scan = 0.0;     // frames: the per-note scan half-width (6.8)
    double foreign_window = 0.0;  // A_top's half-width (4.2c), frames
    FitSettings fit;
    ShiftSettings shift;
    Gate gate;
    // The live-band rule (owner, 2026-12-02): the targets are the kit's
    // beat heads, a note within +-scan of a head is its match, and the
    // share of heads matched is the confidence; no rhythm test.
    bool simple = false;
    int beats_per_bar = 4;  // live level 2: the local lag's 4-bar windows
    // Set for the followers of a moved kit only (kit_return.h).
    const KitReturns* returns = nullptr;
};

// What the analysis knows of a unit beyond report schema 1 (design 11
// lists these for schema 2): for the tests and, later, the preview.
struct UnitDiagnostics {
    std::size_t strong = 0;
    std::size_t foreign = 0;
    int edge_skipped = 0;         // live rule: heads whose note sat at the window's edge, not used
    int beyond_window = 0;        // live rule: heads where it plays whose nearest note is beyond the window
    int sub_active = 0;           // live level 2: subdivision targets where the unit plays
    int sub_matched = 0;          // ... and has a note in reach
    int ambiguous = 0;            // notes near the midpoint of two targets, not moved
    int lag_windows = 0;          // local lag windows looked at
    int lag_confident = 0;        // ... and confident
    int no_note = 0;              // live rule: heads with no note within two beats      // onsets marked foreign (4.2c)
    Spike spike;                  // the acoustic-copy rule (4.2c, rule 2)
    std::vector<Onset> onsets;    // every onset found, foreign and tails included
    CoarseLag lag;
    UnitStats stats;
    double dev_after = 0.0;   // weighted RMS of the residuals (6.3), frames
    double rms_before = 0.0, rms_after = 0.0, worst_before = 0.0;  // I10, frames
    int heads = 0;
    int heads_aligned = 0;
    int heads_unscanned = 0;  // heads with no note within +-scan (6.8), neutral
    int wanted_cuts = 0;      // cuts the fit made before any join was planned
    int skipped_joins = 0;
    double confidence = 0.0;  // C_unit before the vetoes
    std::vector<Match> matches;
    std::vector<Piece> pieces;
    std::vector<JoinPlan> joins;
    GuitarRuling guitar;      // compressed units (sync-tracks-guitar.md 00.4)
    std::vector<std::int64_t> slack;  // eps_k per piece (7.4): applied shift - wanted shift, frames
};

void sync_unit(const Members& audio, const std::vector<Onset>& onsets, const std::vector<Target>& targets,
               const BeatGrid& grid, const UnitSettings& s, SyncUnit& u, UnitDiagnostics& d);

}  // namespace sonora::analyze::synctracks
