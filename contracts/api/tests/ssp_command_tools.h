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

// Catalogue ids no tool runs.
inline constexpr Exclusion kCommandExclusions[] = {
    {"edit.mode.shuffle", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"edit.mode.slip", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"edit.mode.spot", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"edit.mode.grid", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"edit.mode.next", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.smart", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.zoom", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.trim", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.select", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.grab", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.scrub", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.pencil", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tool.next", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.in", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.out", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.vertical_in", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.vertical_out", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.toggle", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.fit_session", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"zoom.fit_selection", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"focus.commands", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"track.height", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"track.height_up", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"track.height_down", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"track.height_fit", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"track.hide", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"track.show_all", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"marker.recall", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"edit.cursor_next_clip_boundary", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"edit.cursor_prev_clip_boundary", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"comp.toggle_lanes", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"comp.toggle_quick_swipe", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"nudge.value.next", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"window.toggle_mix_edit", "view_only",
     "A window or window layout of the interface."},
    {"window.transport", "view_only",
     "A window or window layout of the interface."},
    {"window.undo_history", "view_only",
     "A window or window layout of the interface."},
    {"window.memory_locations", "view_only",
     "A window or window layout of the interface."},
    {"window.event_list", "view_only",
     "A window or window layout of the interface."},
    {"window.tracks_list", "view_only",
     "A window or window layout of the interface."},
    {"window.groups_list", "view_only",
     "A window or window layout of the interface."},
    {"edit.sync_tracks", "view_only",
     "Opens a window of the interface; its Apply is one undoable edit."},
    {"window.latency", "view_only",
     "A window or window layout of the interface."},
    {"window.loops", "view_only",
     "A window or window layout of the interface."},
    {"window.bounce", "view_only",
     "A window or window layout of the interface."},
    {"window.preferences", "view_only",
     "A window or window layout of the interface."},
    {"window.configurations", "view_only",
     "A window or window layout of the interface."},
    {"window.config_store", "view_only",
     "A window or window layout of the interface."},
    {"window.config_recall", "view_only",
     "A window or window layout of the interface."},
    {"slot.next", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.previous", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.browse", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.bypass", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.remove", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.editor", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.move_up", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.move_down", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"slot.compare", "view_only",
     "The insert cursor and its keys: how the operator works the Mix window."},
    {"track.select", "view_only",
     "The engine has no selection; tools take an explicit range and tracks."},
    {"track.select_next", "view_only",
     "The engine has no selection; tools take an explicit range and tracks."},
    {"track.select_previous", "view_only",
     "The engine has no selection; tools take an explicit range and tracks."},
    {"edit.select_all", "view_only",
     "The engine has no selection; tools take an explicit range and tracks."},
    {"automation.write_selection", "view_only",
     "Selection-driven; automation.edit takes an explicit lane and range."},
    {"automation.snapshot", "view_only",
     "Selection-driven; automation.edit takes an explicit lane and range."},
    {"automation.thin", "view_only",
     "Selection-driven; automation.edit takes an explicit lane and range."},
    {"automation.toggle_follows_edit", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"pitch.edit", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tempo.track", "view_only",
     "Changes how the operator looks at the session, not the session."},
    {"tempo.undo", "view_only",
     "The interface's own tempo history; the agent undoes with agent.rollback."},
    {"tempo.redo", "view_only",
     "The interface's own tempo history; the agent undoes with agent.rollback."},
    {"window.step_sequencer", "out_of_scope_midi",
     "MIDI is out of scope (owner)."},
    {"audio.device.list", "system",
     "Appliance state, not the session: the agent never changes the device or the rate."},
    {"audio.device.select", "system",
     "Appliance state, not the session: the agent never changes the device or the rate."},
    {"devices.list", "system",
     "Appliance state, not the session: the agent never changes the device or the rate."},
    {"devices.set_master", "system",
     "Appliance state, not the session: the agent never changes the device or the rate."},
    {"devices.measure_latency", "system",
     "Appliance state, not the session: the agent never changes the device or the rate."},
    {"engine.rate.switch", "system",
     "Appliance state, not the session: the agent never changes the device or the rate."},
    {"app.quit", "system",
     "Would stop the agent's own engine."},
    {"plugin.editor.open", "system",
     "A plugin's own window or graph display, not session state."},
    {"plugin.editor.close", "system",
     "A plugin's own window or graph display, not session state."},
    {"plugin.graph.watch", "system",
     "A plugin's own window or graph display, not session state."},
    {"plugin.graph.unwatch", "system",
     "A plugin's own window or graph display, not session state."},
    {"about.get", "system",
     "The engine's version and build, not session state."},
    {"agent.approve", "system",
     "The operator's decision on the agent's work; the agent never approves itself."},
    {"agent.reject", "system",
     "The operator's decision on the agent's work; the agent never approves itself."},
    {"agent.apply", "engine_only",
     "Carrier of the write tools' operations; each tool stages through it."},
    {"agent.command", "engine_only",
     "The bridge the generated command tools run through, not a tool."},
    {"mix.plan.apply", "engine_only",
     "Applies the assistant's plan on the operator's approval; the agent stages its own writes."},
    {"mix.refx.register", "engine_only",
     "Carrier of analyze.reference_fx's numbers; that tool registers the style through it."},
    {"loudness.monitor.source", "view_only",
     "Chooses which strip the operator's loudness monitor shows, not the session."},
    {"loudness.monitor.reset", "view_only",
     "Chooses which strip the operator's loudness monitor shows, not the session."},    {"session.unused.scan", "system",
     "Reads which session audio files no reader uses; only the operator's dialog asks it."},
    {"session.unused.page", "system",
     "Reads which session audio files no reader uses; only the operator's dialog asks it."},
    {"session.unused.remove", "system",
     "Moves session audio files into the session trash on the operator's confirmation; the agent never removes audio."},
    {"session.trash.list", "system",
     "Lists the session trash for the operator's trash window, not session state."},
    {"session.trash.restore", "system",
     "Moves trashed audio files back on the operator's choice; the agent never moves audio files."},
    {"session.trash.purge", "system",
     "Deletes trashed audio files for good on the operator's confirmation; the agent never deletes audio."},
    {"session.remove_unused_audio", "view_only",
     "Opens a dialog of the interface; its action is the operator's confirmation."},
    {"window.session_trash", "view_only",
     "A window or window layout of the interface."},
    {"edit.remove_unused_tracks", "view_only",
     "Deletes tracks on the operator's command in the interface; the agent deletes tracks with track.delete."},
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
    "transport.record_ready", "transport.toggle_record", "transport.punch",
    "transport.return_to_zero", "transport.locate", "transport.go_to_end", "transport.rewind",
    "transport.fast_forward", "transport.toggle_loop", "transport.toggle_loop_record",
    "transport.toggle_cycle", "transport.cycle_selection", "transport.punch_selection",
    "transport.clear_punch", "transport.set_pre_roll", "transport.set_post_roll",
    "transport.toggle_input_only", "transport.toggle_pre_post_roll",
    "transport.toggle_quick_punch", "transport.toggle_click", "transport.toggle_count_off",
    "click.set_level", "click.toggle_mute", "click.set_output",
    "transport.play_half_speed", "transport.varispeed", "track.arm", "track.disarm",
    "track.toggle_arm", "track.arm_all", "meters.reset", "loudness.monitor.source",
    "loudness.monitor.reset", "mix.bounce_cancel", "track.freeze",
    "track.process_selection", "track.unfreeze", "track.render_cancel", "track.disarm_all",
    "track.toggle_mute", "track.toggle_solo", "track.toggle_input_monitor",
    "track.toggle_track_punch", "track.toggle_record_safe", "track.step_automation_mode",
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
    "zoom.in", "zoom.out", "zoom.vertical_in", "zoom.vertical_out", "zoom.toggle",
    "zoom.fit_session", "zoom.fit_selection", "nudge.forward", "nudge.back",
    "nudge.value.next", "edit.undo", "edit.redo", "edit.copy", "edit.paste",
    "automation.write_selection", "automation.snapshot", "automation.thin",
    "automation.toggle_follows_edit", "edit.duplicate", "edit.repeat", "edit.insert_time",
    "edit.spot", "edit.select_all", "edit.trim_start_to_insertion",
    "edit.trim_end_to_insertion", "edit.separate_at_selection", "edit.heal_separation",
    "edit.consolidate", "edit.fade_to_start", "edit.fade_to_end", "edit.fade_selection",
    "edit.fades", "edit.fades_remove", "marker.add", "marker.recall",
    "edit.cursor_next_clip_boundary", "edit.cursor_prev_clip_boundary", "comp.toggle_lanes",
    "comp.toggle_quick_swipe", "comp.copy_to_main", "comp.new", "session.place_recovered",
    "session.leave_recovered", "session.consolidate", "session.consolidate_cancel",
    "latency.measure", "latency.cancel", "latency.set", "sync.ltc.set", "plugin.rescan",
    "plugin.block", "plugin.unblock", "plugin.editor.open", "plugin.editor.close",
    "audio.device.list", "audio.device.select", "devices.list", "devices.set_master",
    "devices.measure_latency", "loop.preview.start", "loop.preview.stop", "engine.rate.switch",
    "plugin.graph.watch", "plugin.graph.unwatch", "plugin.retry", "mix.plan.propose",
    "mix.features", "mix.plan.apply", "mix.refx.register", "agent.begin", "agent.read",
    "agent.apply", "agent.diff",
    "agent.measure", "agent.note", "agent.commit", "agent.rollback", "agent.approve",
    "agent.reject", "agent.command", "focus.commands", "window.toggle_mix_edit",
    "window.transport", "window.undo_history", "window.memory_locations", "window.event_list",
    "track.height", "track.height_up", "track.height_down", "track.height_fit", "track.hide",
    "track.show_all", "window.tracks_list", "window.groups_list",
    "edit.sync_tracks", "window.latency", "window.loops", "window.step_sequencer", "window.bounce",
    "window.preferences", "window.configurations", "window.config_store",
    "window.config_recall", "app.save", "app.quit",
    // The insert cursor and its keys (interface only).
    "slot.next", "slot.previous", "slot.browse", "slot.bypass", "slot.remove", "slot.editor", "slot.move_up", "slot.move_down", "slot.compare",
    // Protocol 112/113: a version query, and a plug-in file slot whose old
    // file stays on disk (undoable, like insert.replace).
    "about.get", "plugin.file.get", "plugin.file.set",
    // Protocol 114: an A/B listen at matched loudness; the plan is not applied.
    "mix.plan.ab",
    // Protocol 121: the unused-audio preview and the trash's listing.
    "session.unused.scan", "session.unused.page", "session.trash.list",
    "session.remove_unused_audio", "window.session_trash",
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
