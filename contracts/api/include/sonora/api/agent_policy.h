// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mix agent's safety policy as data (ADR-0338): which model operations
// an ssp/1 tool may stage, the value ranges, and the budget per job. The
// tool server and the engine both check every call against these tables
// with the pure functions below; neither trusts the model.
//
// A value outside its range is refused, never clamped: a clamped value hides
// the model's mistake. The refusal starts with kAgentPolicy and names the
// range, so the model can correct itself.
//
// Operations are named by op_codec's "op" kind ("AddBus"), so this header
// reads no model type (ADR-0007 §1). Not on the audio thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "sonora/api/agent_control.h"

namespace sonora::api {

// Whose object the operation may touch.
enum class AgentReach : uint32_t {
    Any = 0,           // any strip of the session
    AgentCreated = 1,  // only what this agent session created
};

struct AgentOpRule {
    const char* op;     // op_codec kind
    const char* tool;   // the ssp/1 tool that stages it
    AgentReach reach;
};

// The allow-list. The agent creates buses, auxes and sends itself (owner,
// 2026-11-21: the operator creates none); it never creates an audio, MIDI
// or instrument track, and never removes what it did not add.
inline constexpr AgentOpRule kAgentAllowedOps[] = {
    {"AddBus", "bus.add", AgentReach::Any},   // buses and aux returns
    {"AddBus", "aux.add", AgentReach::Any},
    {"RemoveBus", "bus.remove", AgentReach::AgentCreated},
    {"AddSend", "send.add", AgentReach::Any},
    {"SetSendMix", "send.set", AgentReach::Any},
    {"RemoveSend", "send.remove", AgentReach::AgentCreated},
    {"AddInsert", "insert.add", AgentReach::Any},
    {"MoveInsert", "insert.move", AgentReach::Any},
    {"SetInsertBypass", "insert.bypass", AgentReach::Any},
    {"SetInsertParams", "insert.set_params", AgentReach::Any},
    {"RemoveInsert", "insert.remove", AgentReach::AgentCreated},
    {"SetMix", "strip.set", AgentReach::Any},
    {"SetBusMix", "bus.set", AgentReach::Any},
    {"SetOutput", "route.set_output", AgentReach::Any},
    {"SetBusPath", "bus.set", AgentReach::AgentCreated},
    {"SetGroup", "group.set", AgentReach::Any},
    {"SetVca", "vca.set", AgentReach::Any},
    {"SetVcaMix", "vca.set", AgentReach::Any},
    {"SetFolder", "folder.set", AgentReach::Any},
    {"SetTrackName", "strip.rename", AgentReach::AgentCreated},
    {"SetTrackColour", "strip.colour", AgentReach::AgentCreated},
};

// Named so the refusal says why; anything in neither list is refused too.
inline constexpr const char* kAgentForbiddenOps[] = {
    "AddTrack", "RemoveTrack", "DuplicateTrack", "ReorderTracks",
    "AddSource", "RelinkSource", "SetSettings", "SetMonitorBus", "RouteToHardware",
    "PlaceRegion", "RecordTake", "RecordLoopTake", "MoveRegion", "TrimRegion",
    "SplitRegion", "RemoveRegion", "ShiftRegions", "SetRegionSources",
    "AddPlaylist", "RemovePlaylist", "SetActivePlaylist",
    "AddMarker", "MoveMarker", "RemoveMarker", "EditAutomation",
    "AddMidiSource", "PlaceMidiRegion", "EditMidi", "SetMidiRouting",
    "Compound",
};

enum class AgentLimit : uint32_t {
    TrackFader = 0,        // dB
    MasterFader = 1,       // dB
    SendLevel = 2,         // dB
    FaderChange = 3,       // dB moved per strip in one session, either way
    ReturnWet = 4,         // % on a return
    InsertWet = 5,         // % on an insert
    ReturnHighPass = 6,    // Hz, forced on agent-created reverb returns
    EqGain = 7,            // dB per band
    MasterEqGain = 8,      // dB per band on the Master
    MakeupGain = 9,        // dB
    LimiterCeiling = 10,   // dBTP
};

struct AgentRange {
    AgentLimit limit;
    const char* name;   // the x-ssp-limit word in the schemas
    double min;
    double max;
    const char* unit;
};

inline constexpr AgentRange kAgentRanges[] = {
    {AgentLimit::TrackFader, "track_fader", -60.0, 6.0, "dB"},
    {AgentLimit::MasterFader, "master_fader", -6.0, 0.0, "dB"},
    {AgentLimit::SendLevel, "send_level", -60.0, 0.0, "dB"},
    {AgentLimit::FaderChange, "fader_change", -12.0, 12.0, "dB"},
    {AgentLimit::ReturnWet, "return_wet", 0.0, 100.0, "%"},
    {AgentLimit::InsertWet, "insert_wet", 0.0, 30.0, "%"},
    {AgentLimit::ReturnHighPass, "return_high_pass", 60.0, 20000.0, "Hz"},
    {AgentLimit::EqGain, "eq_gain", -12.0, 12.0, "dB"},
    {AgentLimit::MasterEqGain, "master_eq_gain", -6.0, 6.0, "dB"},
    {AgentLimit::MakeupGain, "makeup_gain", 0.0, 12.0, "dB"},
    {AgentLimit::LimiterCeiling, "limiter_ceiling", -60.0, -0.5, "dBTP"},
};

const AgentOpRule* find_agent_op(const std::string& op);
const AgentRange* find_agent_range(const std::string& name);
const AgentRange& agent_range(AgentLimit limit);

// True when `op` is on the allow-list and `tool` is the tool that stages
// it. False, `why` starting with kAgentPolicy, otherwise.
bool check_agent_op(const std::string& op, const std::string& tool, std::string& why);
// True for a finite value inside the range, bounds included; never clamps.
// "agent: refused by policy: track_fader -70 dB is outside -60..6 dB".
bool check_agent_value(AgentLimit limit, double value, std::string& why);

// What a job has spent; the server and the engine each keep one.
struct AgentUsage {
    uint32_t ops = 0;
    uint32_t calls = 0;
    uint32_t renders = 0;
    uint32_t seconds = 0;
};
// Whether one more call staging `ops` members (or one more render) fits.
// False, `why` starting with kAgentBudget and naming the limit, otherwise.
bool check_agent_budget(const AgentBudget& budget, const AgentUsage& used, uint32_t ops,
                        bool render, std::string& why);

// The commit gate: Mix and Master jobs must have measured after their last
// write. Recording is not a refusal here: the commit is held (AgentState).
bool check_agent_commit(AgentJob job, bool measured_since_last_write, std::string& why);

}  // namespace sonora::api
