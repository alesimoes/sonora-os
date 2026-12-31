// SPDX-License-Identifier: GPL-3.0-or-later
//
// How every catalogue command meets ssp/1 (ADR-0341, docs/protocol/ssp/v1/
// coverage.json): excluded with a reason class, run by a hand-written tool,
// or run by a tool generated from its CommandSpec; and whether it is
// destructive or explicitly harmless. The generator and the coverage test
// share these tables, so a new catalogue id fails the test until someone
// classifies it here. Test-side only: nothing in the engine reads them.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/command.h"

namespace sonora::api::ssptools {

struct Exclusion {
    const char* id;
    const char* cls;   // coverage.schema.json's "excluded" enum
    const char* why;
};

// Catalogue ids no tool runs. ADR-0380 left only these: the carriers, the
// operator's decisions, the engine's own stop and MIDI (Appendix A of
// planning/plans/live-agent-full-mix.md).
inline constexpr Exclusion kCommandExclusions[] = {
    {"window.step_sequencer", "out_of_scope_midi",
     "MIDI is out of scope (owner)."},
    {"app.quit", "system",
     "Would stop the agent's own engine."},
    {"agent.approve", "system",
     "The operator's decision on the agent's work; the agent never approves itself."},
    {"agent.reject", "system",
     "The operator's decision on the agent's work; the agent never approves itself."},
    {"agent.choice", "system",
     "The operator's choice of how the agent's jobs run; the agent never makes it."},
    {"agent.apply", "engine_only",
     "Carrier of the write tools' operations; each tool stages through it."},
    {"agent.command", "engine_only",
     "The bridge the generated command tools run through, not a tool."},
    {"mix.plan.apply", "engine_only",
     "Applies the assistant's plan on the operator's approval; the agent stages its own writes."},
    {"mix.refx.register", "engine_only",
     "Carrier of analyze.reference_fx's numbers; that tool registers the style through it."},
    // ADR-0380 review: kAgentInterfaceDocumentCommands, refused by agent.command.
    {"slot.bypass", "system",
     "Edits the insert at the interface's cursor, outside the job; the agent stages it by insert id with insert.remove, insert.bypass, insert.move or insert.set_params."},
    {"slot.compare", "system",
     "Edits the insert at the interface's cursor, outside the job; the agent stages it by insert id with insert.remove, insert.bypass, insert.move or insert.set_params."},
    {"slot.move_down", "system",
     "Edits the insert at the interface's cursor, outside the job; the agent stages it by insert id with insert.remove, insert.bypass, insert.move or insert.set_params."},
    {"slot.move_up", "system",
     "Edits the insert at the interface's cursor, outside the job; the agent stages it by insert id with insert.remove, insert.bypass, insert.move or insert.set_params."},
    {"slot.remove", "system",
     "Edits the insert at the interface's cursor, outside the job; the agent stages it by insert id with insert.remove, insert.bypass, insert.move or insert.set_params."},
};

// Catalogue ids a hand-written schema already serves.
struct Alias {
    const char* command;
    const char* tool;
};
inline constexpr Alias kCommandAliases[] = {
    {"agent.begin", "agent.begin"},
    {"agent.commit", "agent.commit"},
    {"agent.diff", "agent.diff"},
    {"agent.note", "agent.note"},
    {"agent.rollback", "agent.rollback"},
    {"agent.read", "session.read"},
    {"agent.measure", "measure.render"},
    {"mix.render_subset", "render.subset"},
    {"latency.report", "latency.report"},   // a read answering the report, LatencyProvider
    {"mix.plan.propose", "plan.propose"},
    // Slice T3a: typed transport tools (x-ssp-kind "transport"), whose
    // fields the server turns into the argument text and checks first.
    {"transport.locate", "transport.locate"},
    {"transport.set_pre_roll", "transport.set_pre_roll"},
    {"transport.set_post_roll", "transport.set_post_roll"},
    {"transport.play", "transport.play"},
    {"transport.toggle_play", "transport.toggle_play"},
    {"transport.toggle_loop", "transport.toggle_loop"},
    {"transport.toggle_loop_record", "transport.toggle_loop_record"},
    {"transport.toggle_cycle", "transport.toggle_cycle"},
    {"transport.cycle_selection", "transport.cycle_selection"},
    {"transport.punch_selection", "transport.punch_selection"},
    {"transport.varispeed", "transport.varispeed"},
    // ADR-0380 U2: the view, window, tool and insert-cursor ids, relayed to
    // the interface by the one ui.command tool (kAgentUiCommands).
    {"automation.toggle_follows_edit", "ui.command"},
    {"balance.analysis.reset", "ui.command"},
    {"balance.analysis.set", "ui.command"},
    {"comp.toggle_lanes", "ui.command"},
    {"comp.toggle_quick_swipe", "ui.command"},
    {"edit.cursor_next_clip_boundary", "ui.command"},
    {"edit.cursor_prev_clip_boundary", "ui.command"},
    {"edit.mode.grid", "ui.command"},
    {"edit.mode.next", "ui.command"},
    {"edit.mode.shuffle", "ui.command"},
    {"edit.mode.slip", "ui.command"},
    {"edit.mode.spot", "ui.command"},
    {"focus.commands", "ui.command"},
    {"loudness.monitor.reset", "ui.command"},
    {"loudness.monitor.source", "ui.command"},
    {"marker.recall", "ui.command"},
    {"nudge.value.next", "ui.command"},
    {"pitch.edit", "ui.command"},
    {"plugin.editor.close", "ui.command"},
    {"plugin.editor.open", "ui.command"},
    {"plugin.graph.unwatch", "ui.command"},
    {"plugin.graph.watch", "ui.command"},
    {"slot.browse", "ui.command"},
    {"slot.editor", "ui.command"},
    {"slot.next", "ui.command"},
    {"slot.previous", "ui.command"},
    {"tempo.track", "ui.command"},
    {"tool.grab", "ui.command"},
    {"tool.grab.object", "ui.command"},
    {"tool.grab.separation", "ui.command"},
    {"tool.grab.time", "ui.command"},
    {"tool.mode.next", "ui.command"},
    {"tool.next", "ui.command"},
    {"tool.pencil", "ui.command"},
    {"tool.scrub", "ui.command"},
    {"tool.select", "ui.command"},
    {"tool.smart", "ui.command"},
    {"tool.trim", "ui.command"},
    {"tool.trim.loop", "ui.command"},
    {"tool.trim.standard", "ui.command"},
    {"tool.trim.tce", "ui.command"},
    {"tool.zoom", "ui.command"},
    {"track.height", "ui.command"},
    {"track.height_down", "ui.command"},
    {"track.height_fit", "ui.command"},
    {"track.height_up", "ui.command"},
    {"track.hide", "ui.command"},
    {"track.show_all", "ui.command"},
    {"view.clip_gain_line", "ui.command"},
    {"window.bounce", "ui.command"},
    {"window.config_recall", "ui.command"},
    {"window.config_store", "ui.command"},
    {"window.configurations", "ui.command"},
    {"window.drum_kits", "ui.command"},
    {"window.event_list", "ui.command"},
    {"window.groups_list", "ui.command"},
    {"window.latency", "ui.command"},
    {"window.loops", "ui.command"},
    {"window.memory_locations", "ui.command"},
    {"window.preferences", "ui.command"},
    {"window.session_trash", "ui.command"},
    {"window.toggle_mix_edit", "ui.command"},
    {"window.tracks_list", "ui.command"},
    {"clip.warp", "ui.command"},
    {"edit.extend_next_clip_boundary", "ui.command"},
    {"edit.extend_prev_clip_boundary", "ui.command"},
    {"edit.extend_to_end", "ui.command"},
    {"edit.extend_to_start", "ui.command"},
    {"edit.toggle_snap", "ui.command"},
    {"zoom.preset", "ui.command"},
    {"window.transport", "ui.command"},
    {"window.undo_history", "ui.command"},
    {"zoom.fit_selection", "ui.command"},
    {"zoom.fit_session", "ui.command"},
    {"zoom.in", "ui.command"},
    {"zoom.out", "ui.command"},
    {"zoom.toggle", "ui.command"},
    {"zoom.vertical_in", "ui.command"},
    {"zoom.vertical_out", "ui.command"},
    // ADR-0380 T2: Sync Tracks' window, by its own tool.
    {"edit.sync_tracks", "sync.tracks"},
};

// A model operation a catalogue command makes when the engine runs it: the
// op's coverage row names the command's tool, and the tool's schema lists
// the op in x-ssp-effects. One command per op, the closest one.
struct OpEffect {
    const char* op;
    const char* command;
};
inline constexpr OpEffect kOpEffects[] = {
    {"AddMarker", "marker.add"},
    {"AddPlaylist", "track.playlist_new"},
    {"AddTrack", "track.new"},
    {"DuplicatePlaylist", "track.playlist_duplicate"},
    {"DuplicateTrack", "track.duplicate"},
    {"RemoveFolder", "folder.dissolve"},
    {"RemoveGroup", "group.dissolve"},
    {"RemovePlaylist", "track.playlist_delete_unused"},
    {"RemoveRegion", "edit.clear"},
    {"RemoveTrack", "track.delete"},
    {"RemoveVca", "vca.delete"},
    {"ReorderTracks", "track.move_up"},
    {"SetActivePlaylist", "track.playlist_choose"},
    {"SetClipGroup", "clip.group"},
    {"SetPlaylistName", "track.playlist_rename"},
    {"SetRegionColour", "region.colour"},
    {"SetRegionName", "region.rename"},
    {"SetRegionSources", "sample.edit"},
};

// Every catalogue id that is not in kAgentDestructiveCommands. Decided by
// reading what each does: a command that writes a new file and keeps the old
// one in the pool (consolidate, clip gain render, import, the sample edits,
// freeze) is harmless; one that removes or overwrites is destructive. A new
// id is in neither list until someone decides, and the coverage test fails.
inline constexpr const char* kHarmlessCommands[] = {
    "transport.play", "transport.stop", "transport.toggle_play", "transport.record",
    "transport.playback_start", "transport.playback_stop", "transport.record_ready", "transport.toggle_record", "transport.punch",
    "transport.return_to_zero", "transport.locate", "transport.go_to_end", "transport.rewind",
    "transport.fast_forward", "transport.toggle_loop", "transport.toggle_loop_record",
    "transport.toggle_cycle", "transport.cycle_selection", "transport.punch_selection",
    "transport.clear_punch", "transport.set_pre_roll", "transport.set_post_roll",
    "transport.toggle_input_only", "transport.toggle_pre_post_roll",
    "transport.toggle_quick_punch", "transport.toggle_click", "transport.toggle_count_off",
    "click.set_level", "click.toggle_mute", "click.set_output",
    "transport.play_half_speed", "transport.varispeed", "track.arm", "track.disarm",
    "track.toggle_arm", "track.arm_all", "meters.reset", "loudness.monitor.source",
    "loudness.monitor.reset", "balance.analysis.set", "balance.analysis.reset", "monitor.toggle_mute",
    "monitor.toggle_mono", "monitor.toggle_low_latency", "mix.bounce_cancel", "track.freeze",
    "track.process_selection", "track.unfreeze", "track.render_cancel", "track.disarm_all",
    "track.toggle_mute", "track.toggle_solo", "track.toggle_input_monitor",
    "track.toggle_track_punch", "track.toggle_record_safe", "track.hpf.toggle",
    "track.lpf.toggle", "track.step_automation_mode",
    // Protocol 132 (ADR-0387): strip values, staged; a view toggle.
    "track.hpf.set", "track.lpf.set", "track.polarity.toggle", "track.trim",
    "view.clip_gain_line",
    "track.select", "track.select_next", "track.select_previous", "track.new",
    "track.combine_stereo", "track.split_mono", "track.duplicate", "track.move_up",
    "track.move_down", "track.rename", "track.colour", "vca.new", "folder.new",
    "folder.dissolve", "group.new", "group.dissolve", "group.toggle_suspend", "region.rename",
    "region.colour", "clip.gain", "clip.gain_up", "clip.gain_down", "clip.gain_point",
    "clip.gain_point_remove", "tempo.edit", "tempo.undo", "tempo.redo", "tempo.track",
    "session.key", "pitch.edit", "clip.gain_render", "clip.group", "clip.ungroup", "clip.loop",
    "clip.unloop", "sample.repair", "sample.draw", "sample.silence", "sample.reverse",
    "sample.invert", "sample.gain", "sample.normalize", "sample.fade_in", "sample.fade_out",
    "sample.edit", "audio.elastic", "track.playlist_new", "track.playlist_duplicate",
    "track.playlist_choose", "track.playlist_rename", "edit.mode.shuffle", "edit.mode.slip",
    "edit.mode.spot", "edit.mode.grid", "edit.mode.next", "tool.smart", "tool.zoom",
    "tool.trim", "tool.select", "tool.grab", "tool.scrub", "tool.pencil", "tool.next",
    "tool.trim.standard", "tool.trim.tce", "tool.trim.loop", "tool.grab.time",
    "tool.grab.separation", "tool.grab.object", "tool.mode.next",
    "zoom.in", "zoom.out", "zoom.vertical_in", "zoom.vertical_out", "zoom.toggle",
    "zoom.fit_session", "zoom.fit_selection", "nudge.forward", "nudge.back",
    "nudge.value.next", "edit.undo", "edit.redo", "edit.copy", "edit.paste",
    "automation.write_selection", "automation.snapshot", "automation.thin",
    "automation.dip", "automation.dip.repeat", "automation.clear_lane", "automation.clear_track",
    "edit.move_range_down", "edit.move_range_up", "edit.copy_range_down", "edit.copy_range_up",
    "automation.lane_zoom_in", "automation.lane_zoom_out", "automation.lane_fit",
    "automation.toggle_follows_edit", "edit.duplicate", "edit.repeat", "edit.insert_time",
    "edit.spot", "edit.select_all", "edit.trim_start_to_insertion",
    "edit.trim_end_to_insertion", "edit.separate_at_selection", "edit.heal_separation",
    "edit.consolidate", "edit.fade_to_start", "edit.fade_to_end", "edit.fade_selection",
    "edit.fades", "edit.fades_remove", "marker.add", "marker.recall",
    "edit.cursor_next_clip_boundary", "edit.cursor_prev_clip_boundary", "comp.toggle_lanes",
    "comp.toggle_quick_swipe", "comp.copy_to_main", "comp.new", "session.place_recovered",
    "session.leave_recovered", "session.consolidate", "session.consolidate_cancel",
    "latency.measure", "latency.cancel", "latency.set", "latency.report", "sync.ltc.set", "plugin.rescan",
    "plugin.block", "plugin.unblock", "plugin.editor.open", "plugin.editor.close",
    "audio.device.list", "audio.device.select", "audio.output.select", "devices.list", "devices.set_master",
    "devices.measure_latency", "loop.preview.start", "loop.preview.stop", "engine.rate.switch",
    "plugin.graph.watch", "plugin.graph.unwatch", "plugin.retry", "mix.plan.propose",
    "mix.features", "mix.plan.apply", "mix.refx.register", "agent.begin", "agent.read",
    "agent.apply", "agent.diff",
    "agent.measure", "agent.note", "agent.commit", "agent.rollback", "agent.approve",
    "agent.reject", "agent.choice", "agent.command", "focus.commands", "window.toggle_mix_edit",
    "window.transport", "window.undo_history", "window.memory_locations", "window.event_list",
    "track.height", "track.height_up", "track.height_down", "track.height_fit", "track.hide",
    "track.show_all", "window.tracks_list", "window.groups_list",
    "edit.sync_tracks", "window.latency", "window.loops", "window.step_sequencer", "window.bounce", "window.drum_kits",
    "window.preferences", "window.configurations", "window.config_store",
    "window.config_recall", "app.save", "app.quit",
    // The insert cursor and its keys (interface only).
    "slot.next", "slot.previous", "slot.browse", "slot.bypass", "slot.remove", "slot.editor", "slot.move_up", "slot.move_down", "slot.compare",
    // Protocol 112/113: a version query, and a plug-in file slot whose old
    // file stays on disk (undoable, like insert.replace).
    "about.get", "plugin.file.get", "plugin.file.set",
    // Protocol 114: an A/B listen at matched loudness; the plan is not applied.
    "mix.plan.ab", "mix.render_subset",
    // Protocol 121: the unused-audio preview and the trash's listing.
    "session.unused.scan", "session.unused.page", "session.trash.list",
    "session.remove_unused_audio", "window.session_trash",
    // Protocol 128: a status read, and a Learn that revert=1 takes back.
    "finisher.status", "finisher.learn",
    // The keyboard's reach on the timeline, and a mute that a press undoes.
    "clip.toggle_mute", "clip.warp", "edit.extend_next_clip_boundary",
    "edit.extend_prev_clip_boundary", "edit.extend_to_start", "edit.extend_to_end",
    "edit.toggle_snap", "zoom.preset",
};

struct GeneratedFile {
    std::string path;      // relative to docs/protocol/ssp/v1
    std::string content;
};

const Exclusion* find_exclusion(const std::string& id);
const Alias* find_alias(const std::string& id);
// True when the id gets a generated tool: not excluded, not aliased.
bool is_generated(const std::string& id);
bool is_harmless(const std::string& id);
// Schema, valid example and invalid example of every generated tool.
std::vector<GeneratedFile> generate_command_tools();

}  // namespace sonora::api::ssptools
