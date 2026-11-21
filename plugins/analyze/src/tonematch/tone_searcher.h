// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real ToneSearcher (ADR-0309 §4): CMA-ES over the chain's searchable
// parameters, normalised to [0, 1], seeded at the starting chain, cost = the
// sum of family weight x distance / tolerance over the profile's rows
// (tone_search.h search_cost). Offline only.
//
// Which parameters are searched: the ones the *seed chain lists* on a step
// whose (plugin, parameter id) the profile declares searchable. The profile
// gives the ranges, the seed gives where they apply: the two EQs of a chain
// share the eq's ids, and the seed says which bells each one moves. A
// parameter the seed lists that the profile does not declare (the
// saturator's quality) stays fixed.
//
// The search is deterministic for the request's seed. The seed chain is the
// first evaluation, so the result is never worse than the start. A row that
// is measurable on the reference but not on a candidate costs ten times its
// weight: a candidate must not win by making a feature unmeasurable.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::tonematch {

// A row of the search space: which step's parameter, and its range.
struct SearchDim {
    std::size_t step = 0;
    std::size_t param = 0;  // index in the step's params
    SearchParam range;
};

std::vector<SearchDim> search_dims(const InstrumentProfile& profile, const ChainProposal& seed);
std::vector<double> encode_point(const std::vector<SearchDim>& dims, const ChainProposal& chain);
ChainProposal decode_point(const std::vector<SearchDim>& dims, const ChainProposal& seed, const std::vector<double>& u);

// Cost of a candidate's residuals against the reference rows it should meet.
double candidate_cost(const InstrumentProfile& profile, const FeatureSet& reference, const FeatureSet& ours);

// Stop early when every row is within this share of its tolerance.
constexpr double kConvergedShare = 0.3;
constexpr double kInitialSigma = 0.3;

class CmaToneSearcher final : public ToneSearcher {
public:
    bool search(const SearchRequest& request, ChainRenderer& renderer, FeatureExtractor& extractor,
                SearchProgress& progress, SearchResult& out, std::string& error) override;
};

}  // namespace sonora::analyze::tonematch
