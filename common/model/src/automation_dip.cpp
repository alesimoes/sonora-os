// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0363 contract stage: the request checks are final; the planner itself
// refuses every well-formed request until the curve math lands, so a caller
// built against this header never submits a half-made Compound.
#include "sonora/model/automation_dip.h"

#include <cmath>

namespace sonora::model {

std::string dip_request_refusal(const DipRequest& request) {
    if (request.tracks.empty()) return "Automation Dip needs at least one track";
    if (request.from < 0 || request.from >= request.to) {
        return "Automation Dip needs a range that ends after it starts";
    }
    if (!std::isfinite(request.db) || std::fabs(request.db) > kMaxDipDb) {
        return "Automation Dip takes at most 48 dB either way";
    }
    if (request.ramp_in < 0 || request.ramp_out < 0) {
        return "Automation Dip ramps cannot be negative";
    }
    if (request.param != AutomationParam::Volume && request.param != AutomationParam::VolumeTrim) {
        return "Automation Dip writes the Volume or the Volume Trim lane only";
    }
    return {};
}

DipPlan plan_automation_dip(const Snapshot& /*session*/, const DipRequest& request) {
    DipPlan plan;
    plan.refusal = dip_request_refusal(request);
    if (plan.refusal.empty()) plan.refusal = "Automation Dip is not available yet";
    return plan;
}

}  // namespace sonora::model
