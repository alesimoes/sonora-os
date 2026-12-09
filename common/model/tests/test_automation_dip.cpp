// SPDX-License-Identifier: GPL-3.0-or-later
// The Automation Dip contract (ADR-0363 section 1): every malformed request
// is refused with a reason and an empty Compound, never a partial plan.
#include "model_test.h"
#include "sonora/model/automation_dip.h"

namespace {

using namespace sonora::model;

DipRequest valid_request() {
    DipRequest r;
    r.tracks = {1, 2};
    r.from = 48000;
    r.to = 96000;
    r.db = -4.0f;
    r.ramp_in = 2400;
    r.ramp_out = 2400;
    return r;
}

bool refused(const DipRequest& r) {
    const DipPlan plan = plan_automation_dip(Snapshot{}, r);
    return !plan.refusal.empty() && plan.compound.ops.empty() && !dip_request_refusal(r).empty();
}

int refuses_malformed_requests() {
    CHECK(dip_request_refusal(valid_request()).empty());

    DipRequest r = valid_request();
    r.tracks.clear();
    CHECK(refused(r));

    r = valid_request();
    r.to = r.from;
    CHECK(refused(r));
    r.to = r.from - 1;
    CHECK(refused(r));

    r = valid_request();
    r.db = kMaxDipDb + 1.0f;
    CHECK(refused(r));
    r.db = -kMaxDipDb - 1.0f;
    CHECK(refused(r));

    r = valid_request();
    r.ramp_in = -1;
    CHECK(refused(r));

    r = valid_request();
    r.param = AutomationParam::Pan;
    CHECK(refused(r));
    r.param = AutomationParam::VolumeTrim;
    CHECK(dip_request_refusal(r).empty());
    return 0;
}

int a_refused_plan_carries_no_members() {
    const DipPlan plan = plan_automation_dip(Snapshot{}, valid_request());
    CHECK(plan.compound.ops.size() <= kMaxCompoundMembers);
    if (!plan.refusal.empty()) CHECK(plan.compound.ops.empty());
    return 0;
}

}  // namespace

int main() {
    if (refuses_malformed_requests() != 0) return 1;
    if (a_refused_plan_carries_no_members() != 0) return 1;
    std::printf("test_automation_dip: ok\n");
    return 0;
}
