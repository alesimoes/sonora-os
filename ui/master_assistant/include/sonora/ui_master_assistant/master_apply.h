// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply (spec 5.7): the report's chain as ONE Compound, named
// "Master Assistant: Sonora -12". The steps are the MasterAssistantPlanner's
// (ADR-0318 section 6): ordinary insert operations on the Master, a previous
// assistant chain removed in the same step, foreign inserts kept, the chain
// after the last of them so the console stays the last stage. Undo takes the
// whole Compound back, so the Master chain is as it was. No new operation
// exists and nothing is hidden. Nothing is half applied: a refusal returns
// no Compound.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/master_report.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::ui_master {

constexpr const char* kApplyLabelPrefix = "Master Assistant: ";

struct ApplyPlan {
    model::Compound compound;
    // What the plan saw and left alone ("Master insert 1, ...: not
    // adjusted"), for the held notice after Apply.
    std::vector<std::string> notes;
};

// `at` is the session now; the planner numbers its new ids from at.next_id,
// so the caller passes a copy whose next_id is past every id it has handed
// out. False with `why` (the planner's own words) when there is nothing to
// apply: fix in the mix, no room on the Master, no session.
bool build_master_apply(const analyze::MasterReport& report, const model::Snapshot& at, ApplyPlan& out,
                        std::string& why);

// The plugin ids the chain needs (for a catalog check before submitting).
std::vector<std::string> master_plugin_uris(const analyze::MasterReport& report);

}  // namespace sonora::ui_master
