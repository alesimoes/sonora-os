// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real MixBalanceSearcher (ADR-0315 §4). It measures the mix, searches
// the three stages of mb_stages.h on the surrogate of mb_model.h, then renders
// the candidate through the real `eq` and `multiband` (the MixRenderer the
// caller gives, NativeChainRenderer underneath) and measures what came out:
// that, not the surrogate, is what the report states. What the render
// measured above the surrogate corrects it for up to two more rounds of the
// bus stages. A candidate that does not lower the residuals is dropped, so an
// already balanced mix, or one no allowed setting helps, gets an empty
// proposal with its honest residuals.
//
// The loudness is held by an output trim on the bus eq, and the multiband's
// real gain reduction and the crest reduction are held inside their limits by
// scaling its ratios back, each from what the render measured.
// Deterministic for a seed; stops at the budget or on cancel with the best
// candidate it has verified.
#pragma once

#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

class NativeMixBalanceSearcher final : public MixBalanceSearcher {
public:
    bool search(const MixSearchRequest& request, MixRenderer& renderer, MixFeatureExtractor& extractor,
                SearchProgress& progress, MixSearchResult& out, std::string& error) override;
};

}  // namespace sonora::analyze::mixbalance
