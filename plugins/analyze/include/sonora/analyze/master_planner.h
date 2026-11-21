// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant as a PlanSource (ADR-0038, ADR-0318 §6): a report's
// proposal turned into ordinary insert and parameter operations on the
// Master strip (StripKind::Master), as one plan = one undo step. A previous
// Master Assistant chain is replaced; foreign inserts are kept and named in
// the plan's notes. The console's auto-level stays off and its ceiling set,
// which is what tells the Bounce window the master chain owns loudness.
// The plan never touches a track: "fix in the mix" proposes nothing.
//
// propose() refuses, with its reason, when there is no session, when the
// report says "fix in the mix", when the chain does not end with the console
// (which holds the ceiling, with auto-level off), or when the Master has no
// room for it. The chain goes after any foreign insert the Master holds, and
// its inserts carry kMasterAssistantTag in their names (master_loudness_owner.h)
// so a later plan finds and replaces them.
#pragma once

#include <string>
#include <utility>

#include "sonora/analyze/master_report.h"
#include "sonora/model/plan.h"

namespace sonora::analyze {

class MasterAssistantPlanner final : public model::PlanSource {
public:
    explicit MasterAssistantPlanner(MasterReport report) : report_(std::move(report)) {}

    bool propose(const model::Snapshot& at, model::Plan& out, std::string& error) override;

    const MasterReport& report() const { return report_; }

private:
    MasterReport report_;
};

}  // namespace sonora::analyze
