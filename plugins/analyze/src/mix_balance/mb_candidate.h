// SPDX-License-Identifier: GPL-3.0-or-later
//
// A candidate is the searched settings in the model's terms; the proposal is
// the same settings as ordinary eq and multiband inserts with the lines the
// window shows (ADR-0315 §4). Nothing is hidden: every value in a candidate
// is a value of the proposal.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "mb_stages.h"
#include "sonora/analyze/mix_balance_proposal.h"
#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

struct Candidate {
    std::vector<TrackPlan> tracks;  // one per input track
    EqSettings bus_eq;              // output_db is the loudness trim
    MultibandSettings bus_mb;

    bool empty() const {
        for (const auto& t : tracks)
            if (t.eq.any()) return false;
        return !bus_eq.any() && !bus_mb.any();
    }
};

// Steps for every strip that receives something, the bus eq before the bus
// multiband; residuals and diff are filled by the caller.
MixBalanceProposal build_proposal(const Candidate& c, const std::vector<MixTrackInput>& inputs, const std::string& leader);

// One human line per change, the window's diff list.
std::vector<std::string> build_diff(const Candidate& c, const std::vector<MixTrackInput>& inputs);

}  // namespace sonora::analyze::mixbalance
