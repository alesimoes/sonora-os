// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Automation Dip (ADR-0363 section 1): lower or raise a volume lane on N
// tracks across [from, to], relative to the automation already there, as one
// Compound of EditAutomation members. A planner over existing operations, not
// a new operation, so the wire and the protocol do not change. Its own header
// so model.h and operations.h do not grow. Command thread only: it allocates.

#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::model {

// The largest offset a dip takes either way. A wider request is a typing
// slip, not a mix move; the lane's own range clamps the result anyway.
inline constexpr float kMaxDipDb = 48.0f;

struct DipRequest {
    std::vector<Id> tracks;       // range targets, ascending display order
    Frames from = 0;
    Frames to = 0;                // points land on both ends
    float db = 0.0f;              // negative lowers
    Frames ramp_in = 0;           // shrunk in proportion when longer than the range
    Frames ramp_out = 0;
    AutomationParam param = AutomationParam::Volume;  // Volume or VolumeTrim only
};

struct DipPlan {
    Compound compound;            // empty when refused
    std::vector<Id> clamped;      // tracks whose values hit the lane's range
    std::vector<Id> off_mode;     // tracks in Off: written but not heard until Read
    std::string refusal;          // empty when the plan may be submitted
};

// Never truncates: a plan that would exceed kMaxCompoundMembers or
// kMaxAutomationPoints is refused whole.
DipPlan plan_automation_dip(const Snapshot& session, const DipRequest& request);

// The request checks that need no session (no tracks, from >= to, db outside
// kMaxDipDb, a negative ramp, a lane other than Volume/VolumeTrim). Empty when
// the request is well formed.
std::string dip_request_refusal(const DipRequest& request);

}  // namespace sonora::model
