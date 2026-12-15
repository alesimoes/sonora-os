// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the mixer, insert, send, bus and routing write tools stage
// (ai.agent_protocol section 14, the schemas under docs/protocol/ssp/v1):
// each plan reads the staged session and one call's arguments and returns
// the model operations, or the one-line refusal. Pure, as track_plan.h.
//
// The plans translate and never judge: a fader past ADR-0338's range, a
// parameter past its limit, an op Careful forbids or a removal of what the
// agent did not add is the engine's AgentSession refusal (agent_policy.h),
// so the server cannot be a way around it. A mix op replaces a whole strip's
// values in the model, so the fields the call leaves out are copied from the
// staged copy, never reset.
//
// Ids are the session read's: "trk:12", "bus:3", "master", "ins:12/2" (the
// owner's id or "master", then the slot), "snd:40".
#pragma once

#include "track_plan.h"

namespace sonora::agent::ssp {

TrackPlan plan_strip_set(const PlanInput& in);
TrackPlan plan_bus_add(const PlanInput& in);   // bus.add and aux.add
TrackPlan plan_bus_set(const PlanInput& in);
TrackPlan plan_bus_remove(const PlanInput& in);
TrackPlan plan_send_add(const PlanInput& in);
TrackPlan plan_send_set(const PlanInput& in);
TrackPlan plan_send_remove(const PlanInput& in);
TrackPlan plan_route_set_output(const PlanInput& in);
TrackPlan plan_route_set_hardware(const PlanInput& in);
TrackPlan plan_monitor_set(const PlanInput& in);

// Inserts (write_mix_inserts.cpp).
TrackPlan plan_insert_move(const PlanInput& in);
TrackPlan plan_insert_bypass(const PlanInput& in);
TrackPlan plan_insert_active(const PlanInput& in);
TrackPlan plan_insert_remove(const PlanInput& in);
TrackPlan plan_insert_key(const PlanInput& in);
TrackPlan plan_insert_set_params(const PlanInput& in);
// By catalogue URI (write_mix_insert_add.cpp, ADR-0380 slice T1).
TrackPlan plan_insert_add(const PlanInput& in);
TrackPlan plan_insert_replace(const PlanInput& in);
TrackPlan plan_insert_state(const PlanInput& in);

// Shared by both files.
namespace mix_detail {

TrackPlan refuse(std::string why);
std::string text_of(const json::Value& args, const char* key);
// A strip that owns inserts and sends: a track or a bus. "master" too when
// `master_ok` (its id is model::kMasterOutput).
bool strip_of(const model::Snapshot& s, const std::string& text, bool master_ok, model::Id& id,
              std::string& why);
const model::Bus* find_bus(const model::Snapshot& s, model::Id id);

// The insert an "insert" argument names, "ins:12/2" or "ins:master/0".
struct Found {
    const model::Insert* insert = nullptr;
    model::Id owner = 0;   // a track, a bus, or kMasterOutput
};
bool insert_arg(const PlanInput& in, Found& out, std::string& why);
// The insert chain of a track or bus `owner`, or the Master's.
const std::vector<model::Insert>* chain_of(const model::Snapshot& s, model::Id owner, bool master);

}  // namespace mix_detail

}  // namespace sonora::agent::ssp
