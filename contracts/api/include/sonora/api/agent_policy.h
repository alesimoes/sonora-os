// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mix agent's safety policy as data (ADR-0338, profiles ADR-0341):
// which model operations an ssp/1 tool may stage, the value ranges, and the
// budget per job. The tool server and the engine both check every call
// against these tables with the pure functions below; neither trusts the
// model.
//
// Two profiles. Careful is ADR-0338 byte for byte: the allow-list, the mix
// ranges, the small budget, no transport, file or destructive command.
// Full exposes every action of the session (docs/protocol/ssp/v1/
// coverage.json) with no mix ranges and a larger budget. Both keep the
// token, the audit, one undo per job, refuse-never-clamp, kAgentNeverOps
// and the recording hold.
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

// Refused in Careful, named so the refusal says why; anything in neither
// list is refused there too.
inline constexpr const char* kAgentForbiddenOps[] = {
    "AddTrack", "RemoveTrack", "DuplicateTrack", "ReorderTracks", "SetBusColour",
    "AddSource", "RelinkSource", "SetSettings", "SetMonitorBus", "RouteToHardware",
    "PlaceRegion", "RecordTake", "RecordLoopTake", "MoveRegion", "TrimRegion",
    "SplitRegion", "RemoveRegion", "ShiftRegions", "SetRegionSources",
    "AddPlaylist", "RemovePlaylist", "SetActivePlaylist",
    "AddMarker", "MoveMarker", "SetMarkerRange", "RemoveMarker", "EditAutomation",
    "AddMidiSource", "PlaceMidiRegion", "EditMidi", "SetMidiRouting",
    "Compound",
};

// Refused in every profile: MIDI is out of scope (owner), a nested
// Compound would hide members from the checks, and a take or a source is
// made only by a real recording or an import (transport.record,
// session.import_audio), never forged.
inline constexpr const char* kAgentNeverOps[] = {
    "AddMidiSource", "PlaceMidiRegion", "EditMidi", "SetMidiRouting", "Compound",
    "RecordTake", "RecordLoopTake", "AddSource",
};

// Catalogue ids agent.command refuses in every profile: they stop the
// agent's own engine. The device and rate commands left this list with
// ADR-0380 (plan risk "Device/rate commands"): admitted in Full, refused
// while recording as every command but Stop is.
inline constexpr const char* kAgentNeverCommands[] = {
    "app.quit",
};

// The one command agent.command runs while recording: it keeps the take
// exactly as the operator's Stop does.
inline constexpr const char* kAgentStopCommand = "transport.stop";

// Catalogue ids that delete, overwrite on bounce or save-as, render over
// audio, or discard unsaved work (ADR-0341 §5). Held for the operator's
// approval in every mode, whatever tool asks. Append-only within ssp/1.
// edit.strip_silence removes region stretches as edit.clear does, so it is
// here; clip.gain_render, edit.consolidate, session.consolidate and the
// sample.* edits write a new file and keep the old one in the pool, so they
// are not (2026-11-21, C2 re-review). session.import_audio is (ADR-0348):
// it reads any absolute path on the machine and writes a converted copy
// into the session folder, an act on the operator's disk the operator
// approves, not a session edit an undo takes back.
inline constexpr const char* kAgentDestructiveCommands[] = {
    "track.delete", "vca.delete", "track.playlist_delete_unused", "track.commit",
    "edit.cut", "edit.clear", "edit.delete_time", "clip.gain_line_clear",
    "mix.bounce", "mix.stems", "app.save_as", "app.save_copy_in", "app.save_as_template",
    "app.new_from_template", "edit.strip_silence", "session.import_audio",
    // ADR-0358: move audio files out of the session, back in, or unlink them;
    // delete every unused track at once.
    "session.unused.remove", "session.trash.restore", "session.trash.purge",
    "edit.remove_unused_tracks",
    // Both take audio off the timeline.
    "edit.insert_silence", "edit.trim_to_selection",
};

// ADR-0380: the acts outside the document that no undo takes back. Each is
// held for the operator's agent.approve / agent.reject in every profile and
// mode; `on_overwrite` ones only when their target file already exists (the
// engine knows, the agent does not say), so a bounce to a new file runs at
// once. Every other document edit is staged in the job's one undo step and
// listed under "Removed" when it deletes (kAgentRemovingOps). Append-only.
struct AgentHeldFileAct {
    const char* command;
    bool on_overwrite;
};
inline constexpr AgentHeldFileAct kAgentHeldFileActs[] = {
    {"session.trash.purge", false},  {"mix.bounce", true},       {"mix.stems", true},
    {"app.save_as", true},           {"app.save_copy_in", true}, {"app.save_as_template", true},
};

// Model operations that delete something from the document: a commit reply
// lists each (AgentCommitReply::removed). Append-only.
inline constexpr const char* kAgentRemovingOps[] = {
    "RemoveTrack", "RemoveInsert", "RemoveSend", "RemoveBus", "RemoveRegion",
    "RemovePlaylist", "RemoveMarker",
    // ADR-0380 E2: vca.delete, folder.dissolve and group.dissolve staged.
    "RemoveVca", "RemoveFolder", "RemoveGroup",
};

// Model operations that can overwrite the material next to them: a region
// placed, moved or trimmed over another covers it on the playlist (ADR-0348,
// slice T3b). Full admits them (kAgentForbiddenOps keeps Careful out); a job
// that staged one commits only after the operator's agent.approve, in every
// mode, as a destructive command is held (ADR-0341 §5). Append-only.
inline constexpr const char* kAgentDestructiveOps[] = {
    "PlaceRegion", "MoveRegion", "TrimRegion",
};

// A composite ssp tool and the catalogue id it runs, when the tool is not
// the id itself. Rows are added with the tool, in the same PR.
struct AgentCommandTool {
    const char* tool;
    const char* command;
};
inline constexpr AgentCommandTool kAgentCommandTools[] = {
    {"session.save", "app.save"},
    {"session.save_as", "app.save_as"},
    {"bounce.mix", "mix.bounce"},
    {"session.import", "session.import_audio"},   // ADR-0348
    {"source.import_file", "session.import_audio"},   // ADR-0380 §4, staged
    // ADR-0380 T2: Sync Tracks opens on the interface, whose planner makes
    // the SetPlaylistRegions; the agent cannot forge one region by region.
    {"sync.tracks", "edit.sync_tracks"},
    // Plan finisher.role_rack G1: both render offline through one command
    // (api/subset_render.h); the document is never changed.
    {"render.subset", "mix.render_subset"},
    {"render.solo", "mix.render_subset"},
};

// ADR-0380 §2 and §4: the agent.command pairs the engine turns into model
// operations staged in the job instead of running them, so the job's one
// undo step takes them back and the destructive hold does not apply. The
// engine builds the operations (an import mints AddSource from the file it
// copied into the session); the agent never sends them. The document
// commands of plan slice E2 join this table as they are staged. Append-only.
inline constexpr AgentCommandTool kAgentStagedCommands[] = {
    {"source.import_file", "session.import_audio"},
    // Plan slice E2a (engine/control/src/agent_cmd_tracks.cpp): tracks,
    // playlists, VCAs, folders, groups, markers and strip toggles. The
    // generated tool is the id itself; its targets are the tool's `target`
    // or the argument's key=value words (docs/protocol/ssp/mcp-server.md).
    {"track.new", "track.new"},
    {"track.delete", "track.delete"},
    {"track.duplicate", "track.duplicate"},
    {"track.move_up", "track.move_up"},
    {"track.move_down", "track.move_down"},
    {"track.rename", "track.rename"},
    {"track.colour", "track.colour"},
    {"track.hpf.toggle", "track.hpf.toggle"},
    {"track.lpf.toggle", "track.lpf.toggle"},
    {"track.toggle_record_safe", "track.toggle_record_safe"},
    {"track.toggle_track_punch", "track.toggle_track_punch"},
    {"track.step_automation_mode", "track.step_automation_mode"},
    {"track.playlist_new", "track.playlist_new"},
    {"track.playlist_duplicate", "track.playlist_duplicate"},
    {"track.playlist_choose", "track.playlist_choose"},
    {"track.playlist_rename", "track.playlist_rename"},
    {"track.playlist_delete_unused", "track.playlist_delete_unused"},
    {"vca.new", "vca.new"},
    {"vca.delete", "vca.delete"},
    {"folder.new", "folder.new"},
    {"folder.dissolve", "folder.dissolve"},
    {"group.new", "group.new"},
    {"group.dissolve", "group.dissolve"},
    {"group.toggle_suspend", "group.toggle_suspend"},
    {"marker.add", "marker.add"},
    // Plan slice E2b (agent_cmd_regions.cpp, agent_cmd_edit.cpp): regions
    // and clips named by id, ranges on named tracks, automation lanes.
    {"region.rename", "region.rename"},
    {"region.colour", "region.colour"},
    {"clip.gain", "clip.gain"},
    {"clip.gain_up", "clip.gain_up"},
    {"clip.gain_down", "clip.gain_down"},
    {"clip.gain_line_clear", "clip.gain_line_clear"},
    {"clip.group", "clip.group"},
    {"clip.ungroup", "clip.ungroup"},
    {"edit.fades_remove", "edit.fades_remove"},
    {"edit.fade_to_start", "edit.fade_to_start"},
    {"edit.fade_to_end", "edit.fade_to_end"},
    {"edit.clear", "edit.clear"},
    {"edit.cut", "edit.cut"},
    {"edit.delete_time", "edit.delete_time"},
    {"edit.insert_time", "edit.insert_time"},
    {"edit.separate_at_selection", "edit.separate_at_selection"},
    {"edit.trim_start_to_insertion", "edit.trim_start_to_insertion"},
    {"edit.trim_end_to_insertion", "edit.trim_end_to_insertion"},
    {"automation.clear_lane", "automation.clear_lane"},
    {"automation.clear_track", "automation.clear_track"},
    {"automation.dip", "automation.dip"},
    {"automation.dip.repeat", "automation.dip.repeat"},
    // ADR-0387: the strip values a mix agent sets.
    {"track.hpf.set", "track.hpf.set"},
    {"track.lpf.set", "track.lpf.set"},
    {"track.polarity.toggle", "track.polarity.toggle"},
    {"track.trim", "track.trim"},
};

// ADR-0380 U2: catalogue ids that change how the operator looks at the
// session (views, tools, windows, the selection, the insert cursor), never
// the document. agent.command relays each to the interface as an
// EventKind::InterfaceCommand, which runs it on its own registry; the
// "ui.command" tool names them, and the four selection ids keep their own
// generated tools. Nothing is staged and no undo step is made. Append-only.
inline constexpr const char* kAgentUiCommands[] = {
    "automation.toggle_follows_edit", "comp.toggle_lanes", "comp.toggle_quick_swipe",
    "edit.cursor_next_clip_boundary", "edit.cursor_prev_clip_boundary",
    "edit.mode.grid", "edit.mode.next", "edit.mode.shuffle", "edit.mode.slip", "edit.mode.spot",
    "focus.commands", "loudness.monitor.reset", "loudness.monitor.source", "marker.recall",
    "nudge.value.next", "pitch.edit", "plugin.editor.close", "plugin.editor.open",
    "plugin.graph.unwatch", "plugin.graph.watch",
    "slot.browse", "slot.editor", "slot.next", "slot.previous", "tempo.track",
    "tool.grab", "tool.grab.object", "tool.grab.separation", "tool.grab.time",
    "tool.mode.next", "tool.next", "tool.pencil", "tool.scrub", "tool.select", "tool.smart",
    "tool.trim", "tool.trim.loop", "tool.trim.standard", "tool.trim.tce", "tool.zoom",
    "track.height", "track.height_down", "track.height_fit", "track.height_up", "track.hide",
    "track.show_all",
    "window.bounce", "window.config_recall", "window.config_store", "window.configurations",
    "window.drum_kits", "window.event_list", "window.groups_list", "window.latency", "window.loops",
    "window.memory_locations", "window.preferences", "window.session_trash",
    "window.toggle_mix_edit", "window.tracks_list", "window.transport", "window.undo_history",
    "zoom.fit_selection", "zoom.fit_session", "zoom.in", "zoom.out", "zoom.toggle",
    "zoom.vertical_in", "zoom.vertical_out",
    // These keep their own generated tools. The selection is the
    // interface's; a lane's zoom is a view; the unused-audio dialog is the
    // operator's (its removal, session.unused.remove, is a held act).
    "track.select", "track.select_next", "track.select_previous", "edit.select_all",
    "automation.lane_fit", "automation.lane_zoom_in", "automation.lane_zoom_out",
    "session.remove_unused_audio",
    // Sync Tracks' window (the sync.tracks tool, kAgentCommandTools).
    "edit.sync_tracks",
    "view.clip_gain_line",
    // The selection's ends, snapping and the zoom presets; clip.warp opens a
    // panel, whose Apply is the operator's.
    "edit.extend_next_clip_boundary", "edit.extend_prev_clip_boundary", "edit.extend_to_start",
    "edit.extend_to_end", "edit.toggle_snap", "zoom.preset", "clip.warp",
    // The Reference view's measuring (ADR-0419), as the loudness monitor's.
    "balance.analysis.reset", "balance.analysis.set",
};
// Catalogue ids the interface runs on the document at its insert cursor:
// relayed, they would edit the live session outside the job's undo step and
// its Removed list. agent.command refuses them in every profile; the agent
// stages the same edits by insert id through insert.remove, insert.bypass,
// insert.move and insert.set_params. None may be in kAgentUiCommands.
inline constexpr const char* kAgentInterfaceDocumentCommands[] = {
    "slot.remove", "slot.bypass", "slot.move_up", "slot.move_down", "slot.compare",
};
// The tool that relays any kAgentUiCommands id.
inline constexpr const char* kAgentUiCommandTool = "ui.command";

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

// Careful: true when `op` is on the allow-list and `tool` is the tool that
// stages it. Full: true for any op not in kAgentNeverOps (the engine's
// model still validates it). False, `why` starting with kAgentPolicy,
// otherwise.
bool check_agent_op(AgentProfile profile, const std::string& op, const std::string& tool,
                    std::string& why);
// Careful: true for a finite value inside the range, bounds included;
// never clamps. "agent: refused by policy: track_fader -70 dB is outside
// -60..6 dB". Full: the mix ranges do not apply and only a non-finite
// value is refused; the model's own ranges still refuse at apply.
bool check_agent_value(AgentProfile profile, AgentLimit limit, double value, std::string& why);

// The budget per job: Careful is AgentBudget's defaults (ADR-0338); Full
// 4096 ops, 5000 calls, 200 renders, 4 h (ADR-0341). Full's ops exceed one
// Compound: its commit is several Compounds grouped as one undo step.
AgentBudget agent_budget(AgentProfile profile);

// What a job has spent; the server and the engine each keep one.
struct AgentUsage {
    uint32_t ops = 0;
    uint32_t calls = 0;
    uint32_t renders = 0;
    uint32_t seconds = 0;
};
// Whether one more call staging `ops` members (or one more render) fits
// the profile's budget. False, `why` starting with kAgentBudget and naming
// the limit, otherwise.
bool check_agent_budget(AgentProfile profile, const AgentUsage& used, uint32_t ops, bool render,
                        std::string& why);
// The same against an explicit budget (a test's, or one the engine lowered).
bool check_agent_budget(const AgentBudget& budget, const AgentUsage& used, uint32_t ops,
                        bool render, std::string& why);

// True when `command` is destructive (kAgentDestructiveCommands). Taken
// from the id, never from the caller or the tool's hint, so a tool that
// claims to be harmless cannot carry a destructive command past approval.
bool agent_command_destructive(const std::string& command);
// True when `command` is in kAgentHeldFileActs and, for an on_overwrite
// act, `overwrites_existing_file`. Taken from the id, never from a tool.
bool agent_file_act_held(const std::string& command, bool overwrites_existing_file);
// True when `tool` runs `command` as a kAgentStagedCommands row.
bool agent_command_staged(const std::string& tool, const std::string& command);
// True when `command` is in kAgentUiCommands: the engine relays it to the
// interface instead of running or staging it.
bool agent_command_relayed(const std::string& command);
// ADR-0380: whether agent.command holds `command` for the operator's
// agent.approve. Only a destructive command that is neither staged in the
// job nor a kAgentHeldFileActs act writing over nothing; for an act of that
// table, agent_file_act_held() decides. Asked after check_agent_command()
// refused with kAgentDestructive, which stays the "needs a look" list.
bool agent_command_held(const std::string& tool, const std::string& command,
                        bool overwrites_existing_file);
// True when `op` (model::operation_name) is in kAgentRemovingOps.
bool agent_op_removes(const std::string& op);
// True when `op` (model::operation_name) is in kAgentDestructiveOps: a
// job that staged one is held for review at commit whatever its mode.
bool agent_op_destructive(const std::string& op);
// Whether `target` fits `command`'s CommandTarget (ADR-0348): a Track id
// needs a track index (>= 0), any other id takes none (-1). An id the
// catalogue does not know is refused. False, `why` starting with
// kAgentPolicy, otherwise. Whether the index names a track is the
// engine's check, against its session.
bool check_agent_command_target(const std::string& command, int32_t target, std::string& why);
// True when `tool` may run `command`: a generated tool is the catalogue id
// itself (ADR-0341 §4); kAgentUiCommandTool runs any kAgentUiCommands id;
// any other pair must be in kAgentCommandTools.
bool agent_command_mapped(const std::string& tool, const std::string& command);

// Whether agent.command may run `command` for `tool` now. Refused, in this
// order: in Careful, every command (kAgentPolicy); kAgentNeverCommands in
// any profile (kAgentPolicy); a tool/command pair that is not mapped
// (kAgentPolicy); while recording, anything but kAgentStopCommand
// (kAgentRecording); a destructive command in every mode and profile
// (kAgentDestructive), which the engine does not drop but holds for the
// operator's agent.approve / agent.reject (AgentState::AwaitingReview).
// `mode` is kept for the call's shape; no mode runs a destructive command.
bool check_agent_command(AgentProfile profile, AgentMode mode, const std::string& tool,
                         const std::string& command, bool recording, std::string& why);

// Whether `command` may run at once with `staged` members not committed yet.
// A save (kAgentSaveCommands) writes the document, which does not hold them,
// so it is refused (kAgentPolicy, with the count and what to call) rather
// than reported as saved without the job's work. Never asked of a command
// agent_command_held() holds: that one always goes to the operator, told of
// the staged changes by note_held_save() (api/agent_operator.h).
inline constexpr const char* kAgentSaveCommands[] = {
    "app.save", "app.save_as", "app.save_copy_in", "app.save_as_template",
};
bool check_agent_save(const std::string& command, std::size_t staged, std::string& why);

// The commit gate: Mix and Master jobs must have measured after their last
// write. Recording is not a refusal here: the commit is held (AgentState).
bool check_agent_commit(AgentJob job, bool measured_since_last_write, std::string& why);

}  // namespace sonora::api
