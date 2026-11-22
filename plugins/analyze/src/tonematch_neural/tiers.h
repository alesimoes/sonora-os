// SPDX-License-Identifier: GPL-3.0-or-later
//
// The quality tiers of the neural Tone Match (ADR-0324 §4, plan §1.1): the
// per-feature residuals of a result against the reference, the gate each
// must meet for the tier the case claims, and the tier reached. A missed
// gate drops the tier one step for that feature; below Approximate the
// verdict is Not reached. The window never shows a better word than this.
// Offline only; allocates.
#pragma once

#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"
#include "sonora/analyze/tonematch_neural.h"

namespace sonora::analyze::neural {

constexpr double kCaptureEsrGate = 0.02;  // held-out ESR, gain-matched

// Mean of weight * distance / tolerance over the judged rows, divided by the
// weights: 1.0 is "everywhere at its ADR-0309 tolerance", lower is better.
// Finite always (nothing judged, or a non-finite distance, is kScoreWorst).
constexpr double kScoreWorst = 1.0e6;
double normalised_score(const InstrumentProfile& profile, const std::vector<FeatureResidual>& residuals);

struct TierRequest {
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;
    const FeatureSet* reference = nullptr;
    const FeatureSet* ours = nullptr;
    bool has_esr = false;  // capture, a network result: the held-out ESR
    double esr = 0.0;
    const char* producer = "model";  // "model" or "chain", worded in the reasons
};

struct TierResult {
    sonora::tonematch::Tier tier = sonora::tonematch::Tier::NotReached;
    std::vector<FeatureRow> rows;  // against the gate of the mode's ceiling
};

TierResult evaluate_tiers(const TierRequest& req, const InstrumentProfile& profile);

// The rows as the card's `scores` (name -> residual), file order.
std::vector<std::pair<std::string, float>> row_scores(const std::vector<FeatureRow>& rows);

}  // namespace sonora::analyze::neural
