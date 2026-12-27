// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant end to end (ADR-0318 §4, plan S4): diagnose the whole
// mix, build the analytic seed, search the chain on an excerpt, then VERIFY on
// the whole song and say honestly what landed.
//
// Verification (plan "Search space"): the chain the search returned, pruned of
// the steps that change nothing, is rendered over the whole song and measured.
//  - The crest limit is checked there too, on the whole song: past it, the
//    console's gain is lowered in 1 dB steps (at most 8) until the chain
//    respects it. Loudness never wins silently over the crest.
//  - A loudness miss of more than the tolerance gets ONE bounded gain
//    correction (+-1 dB, ahead of the limiter), kept only if the crest limit
//    still holds and the miss shrinks; one re-verification, no loop.
//  - The cost panel's figures come from the whole-song renders: gain
//    reduction, crest and LRA before and after, the turn-down a -14 LUFS
//    service would apply, and the static gain that makes the A/B
//    loudness-matched (the louder side down by the measured difference).
// A measure that stays red is left red, with a note saying why; the report is
// still a success (an honest failure is a result).
//
// The mix is "fixed in the mix" (report.fix_in_mix) when ADR-0318's three
// conditions hold, or when it is already dense (peak-to-loudness below 8 dB,
// the ADR-0046 threshold): the chain is still reported, with a RED row for the
// mix's own crest (master_notes.cpp), because there is nothing the master can
// take back. The planner proposes nothing for the three conditions; for
// density alone (report.dense_mix) it applies a chain that only lowers the
// level (master_planner.cpp, ADR-0318 §8).
// Offline only; allocates.
#pragma once

#include <cstdint>
#include <string>

#include "master_excerpt.h"
#include "sonora/analyze/master_report.h"
#include "sonora/analyze/master_search.h"
#include "sonora/analyze/mastering_rules.h"

namespace sonora::analyze::master {

constexpr double kDensePlrDb = 8.0;
constexpr int kCrestBackoffSteps = 8;
// A service that normalises to this turns a louder master down (cost panel).
constexpr double kServiceLufs = -14.0;

struct MasterRunOptions {
    LoudnessTarget target;
    SpectralTarget curve;
    int budget = kMasterSearchBudget;
    MasterLowEnd low_end = MasterLowEnd::Curve;
    double loud_excerpt_s = kLoudExcerptS;
    double quiet_excerpt_s = kQuietExcerptS;
    std::uint64_t rng_seed = kMasterSearchSeed;
    // ADR-0046's rule table, the second first guess of the search. Null: the
    // analytic seed alone (the table is data the command loads; see cmd_master).
    const MasteringRules* rules = nullptr;
};

// `cancelled` true: stopped with no report. False return: `error` says why.
bool run_master(const StereoBuffer& song, const MasterRunOptions& options, MasterRenderer& renderer,
                MasterMeasurer& measurer, MasterSearcher& searcher, SearchProgress& progress, MasterReport& report,
                bool& cancelled, std::string& error);

// The honest line for each measure that is not green (master_notes.cpp).
void annotate_residuals(MasterReport& report, const MasterTolerances& tol);

}  // namespace sonora::analyze::master
