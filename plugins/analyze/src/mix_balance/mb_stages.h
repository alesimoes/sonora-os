// SPDX-License-Identifier: GPL-3.0-or-later
//
// The three search stages of ADR-0315 §4, each a CMA-ES run (ADR-0309's
// core) on the surrogate of mb_model.h over the parameters the proposal
// shows:
//  1. anti-masking: for each non-leader track, up to three bell cuts (and a
//     high-pass when the track's own body lies above the sub band) that clear
//     its worst contested cells against the tracks the MaskRule lets it be
//     cut for (the lead, kick against bass, never within one sub-bus);
//     greedy over the tracks, worst first, each seeing the cuts already chosen;
//  2. bus eq: four bands within the bus limit that bring the long-term
//     spectrum to the target's shape;
//  3. bus multiband: gentle ratios and thresholds that bring the band
//     dynamics to the target's range, never past the gain-reduction ceiling.
// The leader is never cut. Cuts are limited to the contract's; the search
// penalises depth so a track within tolerance gets nothing.
// Offline only; allocates.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mb_cma.h"
#include "mb_model.h"
#include "sonora/analyze/mix_balance_mask_rule.h"
#include "sonora/analyze/mix_balance_target.h"

namespace sonora::analyze::mixbalance {

struct TrackPlan {
    EqSettings eq;
    std::vector<std::string> unmasks;  // the maskers a cut makes room for, for the diff text
};

struct StageContext {
    const MixModel& model;
    const MixTolerances& tol;
    const MixLimits& lim;
    StopFn stop;
    std::uint64_t seed = 0;
    int evals = 0;  // surrogate evaluations spent, added up by the stages
    // A cut is judged at this share of its depth at a band's centre: a partial
    // elsewhere in the band gets less of a bell. The searcher lowers it for a
    // second pass when the render shows a cell still contested.
    double cut_margin = 0.75;
};

// A cell a cut is meant to clear.
constexpr double kCandidateFraction = 0.10;
constexpr int kMaxCutsPerTrack = 3;

// `plans` and `gains` have one entry per track; the stage fills both.
void run_masking_stage(StageContext& c, const MaskRule& rule, std::vector<TrackPlan>& plans,
                       std::vector<ErbGains>& gains);

// Tilt-free difference of two band arrays, `a - b` with each mean removed.
void spectrum_deviation(const MixBandArray& a, const MixBandArray& b, MixBandArray& dev);

// True when it chose settings. `bias` is what the real render measured above
// the surrogate's prediction (zero before the first render).
bool run_bus_eq_stage(StageContext& c, const BusBase& base, const MixBandArray& target_spectrum,
                      const MixBandArray& bias_spectrum, EqSettings& out);

bool run_multiband_stage(StageContext& c, const BusBase& base, const ErbGains& bus_gain, const MixTarget& target,
                         const MixBandArray& bias_spectrum, const MixBandArray& bias_dynamics, MultibandSettings& out);

}  // namespace sonora::analyze::mixbalance
