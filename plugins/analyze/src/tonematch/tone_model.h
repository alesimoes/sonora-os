// SPDX-License-Identifier: GPL-3.0-or-later
//
// Extension point for a neural tone model (ADR-0309 follow-ups, ADR-0310): a
// predictor from the reference's features to a starting chain. The search
// stage in this directory is the baseline and the fallback: a model only
// replaces the seed (warm start), the search still refines and the report
// still carries the measured residuals, so a model's output is judged by the
// same metric and applied as the same visible settings. Inference runs only
// in sonora-analyze, never in a `process` (ADR-0011 §4.1).
//
// The seed a model returns must list, on each step, the parameters it wants
// searched (search_dims reads them from the seed). Offline only.
#pragma once

#include <string>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_features.h"

namespace sonora::analyze::tonematch {

class ToneModel {
public:
    virtual ~ToneModel() = default;
    // False with `error` when the model cannot run (a held notice, never a
    // silent fallback: the caller decides to use the baseline seed).
    virtual bool predict_seed(const FeatureSet& reference, const InstrumentProfile& profile, ChainProposal& seed,
                              std::string& error) = 0;
    virtual const char* name() const = 0;
};

}  // namespace sonora::analyze::tonematch
