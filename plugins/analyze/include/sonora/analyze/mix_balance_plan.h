// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's proposal as a PlanSource (ADR-0038/0045, ADR-0315 §4): the
// `eq` and `multiband` steps become ordinary AddInsert operations on the
// strips they were measured for, appended after what each strip already
// holds, so the operator previews the diff, accepts all or part, and takes it
// back with one undo. Nothing is removed or edited: the operator's own
// plugins are never touched.
//
// A track id in the proposal is the session track's id as decimal text (the
// manifest the analyzer was given says so). The mix bus's chain goes on the
// Master's insert chain, before a mastering console if one is already there
// (ADR-0315: Mix Balance acts up to, not including, the master stage); with no
// room before it, the bus steps are left out and named in a note.
// Not reachable from an audio thread.
#pragma once

#include <string>

#include "sonora/analyze/mix_balance_proposal.h"
#include "sonora/model/plan.h"

namespace sonora::analyze {

struct MixBalancePlanConfig {
    bool tracks = true;  // "Apply only bus" clears this
    bool bus = true;     // "Apply only tracks" clears this
};

class MixBalancePlanner final : public model::PlanSource {
public:
    explicit MixBalancePlanner(MixBalanceProposal proposal, MixBalancePlanConfig config = {})
        : proposal_(std::move(proposal)), config_(config) {}

    // Refused, with `error`, when a track the proposal names is not in the
    // session, or when there is nothing to apply.
    bool propose(const model::Snapshot& at, model::Plan& out, std::string& error) override;

    static constexpr const char* kEqUri = "urn:sonora:native:eq";
    static constexpr const char* kMultibandUri = "urn:sonora:native:multiband";
    static constexpr const char* kMasteringUri = "urn:sonora:native:mastering";

private:
    MixBalanceProposal proposal_;
    MixBalancePlanConfig config_;
};

}  // namespace sonora::analyze
