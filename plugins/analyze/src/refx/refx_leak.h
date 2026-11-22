// SPDX-License-Identifier: GPL-3.0-or-later
//
// Separation leakage without ground truth (plan ai.reference_fx_analysis
// §5.1, ADR-0339 amendment). Offline; allocates.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze {

// For each stem s and every other stem k, over the 20 ms frames where k is
// loud (above its median): if s has gaps of its own there (its lower decile
// is under 70 % of its 90th percentile), the lower decile
// of p_s / p_k is the least of k that s ever holds, i.e. the leak gain from
// k; if s stays busy whatever k does, the share of s's power that follows
// k's envelope (regression with an intercept) is the estimate. The leaked
// power is summed over k; leak_db is its share of s's mean power, floored at
// -60 dB, and confidence maps -6 dB -> 0 and -30 dB -> 1 (the plan's cap
// thresholds). A silent stem gets -60 dB and confidence 0. Without ground
// truth this is a proxy: a bleed that is steady and unrelated to the source
// stem's envelope is invisible to it.
class RefxEnvelopeLeakEstimator final : public RefxLeakEstimator {
public:
    bool estimate(const SeparationOutput& sep, std::vector<RefxStemLeak>& out, std::string& error) override;
};

}  // namespace sonora::analyze
