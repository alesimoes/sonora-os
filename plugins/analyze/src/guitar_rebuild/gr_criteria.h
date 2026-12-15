// SPDX-License-Identifier: GPL-3.0-or-later
//
// The acceptance criteria of ADR-0379 §3, as owner-ruled 2026-12-15: every
// band within the user's tolerance of the target (default 1.5 dB); fizz
// (5-9 kHz) never above its target plus that tolerance; mud and harsh index at most 1 dB over the reference; no new
// resonance more than 4 dB over the smoothed curve in 2-5 kHz; integrated
// loudness within 0.5 LU of before; mono correlation below 300 Hz at least
// 0.8. Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "gr_fine.h"
#include "gr_metrics.h"

namespace sonora::analyze::guitar_rebuild {

constexpr double kBandTolDb = 1.5;
constexpr double kFizzOverDb = 0.0;
constexpr double kIndexOverDb = 1.0;
constexpr double kLoudnessTolLu = 0.5;
constexpr double kLowMonoMin = 0.8;

struct CriteriaResult {
    bool met = true;
    std::vector<std::string> failures;  // one sentence each, for the notes
};

// `before` is the guitar as it is, `after` the offline render; the target
// holds the reference's mud and harsh figures.
CriteriaResult evaluate_criteria(const api::RebuildMeasure& target, const SignalMeasure& before,
                                 const SignalMeasure& after, double tolerance_db = kBandTolDb);

// Every fine band (1/96 octave, smoothed over seven, from 150 Hz) within
// kFineTolDb of the target; `fine.residual_db` and its stats are filled.
CriteriaResult evaluate_fine(const FineEq& fine, double tolerance_db = kFineTolDb);

}  // namespace sonora::analyze::guitar_rebuild
