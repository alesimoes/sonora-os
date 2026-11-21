// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_master_assistant/master_apply.h"

#include "sonora/analyze/master_planner.h"
#include "sonora/ui_master_assistant/master_format.h"

namespace sonora::ui_master {

bool build_master_apply(const analyze::MasterReport& report, const model::Snapshot& at, ApplyPlan& out,
                        std::string& why) {
    analyze::MasterAssistantPlanner planner(report);
    model::Plan plan;
    if (!planner.propose(at, plan, why)) return false;
    ApplyPlan result;
    result.compound.label = kApplyLabelPrefix + target_label(report.target);
    for (const auto& step : plan.steps) result.compound.ops.push_back(step.op);
    for (const auto& n : plan.notes)
        if (n.subject.rfind("Master insert", 0) == 0) result.notes.push_back(n.subject + ": " + n.text);
    out = std::move(result);
    return true;
}

std::vector<std::string> master_plugin_uris(const analyze::MasterReport& report) {
    std::vector<std::string> out;
    for (const auto& s : report.proposal.steps) out.push_back("urn:sonora:native:" + s.plugin_id);
    return out;
}

}  // namespace sonora::ui_master
