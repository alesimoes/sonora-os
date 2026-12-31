// SPDX-License-Identifier: GPL-3.0-or-later
//
// The command vocabulary every interface surface binds to, and the domain
// each command belongs to (ADR-0007 §5).
//
// Key maps are data (keymaps/*.json) and name commands by stable string id.
// Nothing here is reachable from Session::process(): it allocates, it holds
// std::function, it builds strings. The dispatcher runs on the GUI thread or
// in the terminal loop and reaches the audio thread only through the atomics
// on Track and Transport, which is the whole point of keeping it separate.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace sonora {

// Some commands act on a track; most act on the session as a whole. This build
// has no track selection, so a command that wants a target and is invoked
// without one fails -- it does not guess a track number. When a selection
// exists, that is what a target-less invocation will act on; until then
// ensure_essentials() and the footer treat such a binding as unusable.
enum class CommandTarget {
    None,   // transport.play, edit.undo
    Track,  // track.arm, track.toggle_mute
};

// Who runs a command (ADR-0007 §5). An interface dispatches Interface
// commands to its own registry and sends Engine commands to the engine as
// api::CommandRequest; the engine installs handlers for Engine commands only.
// The default for anything not listed as Interface is Engine: what is saved
// in the session is engine state, how the operator looks at it is not.
enum class CommandDomain {
    Engine,     // transport.*, track.*, edit operations, nudge.*, app.save
    Interface,  // tool.*, zoom.*, edit.mode.*, focus.*, window.transport,
                // window.undo_history, window.memory_locations, window.event_list, app.quit,
                // track.height, track.hide, track.show_all, window.tracks_list,
                // window.groups_list,
                // app.save_as_template, app.new_from_template, marker.recall,
                // edit.cursor_next_clip_boundary, edit.cursor_prev_clip_boundary,
                // slot.* (the insert cursor and the keys that act on it)
};

struct CommandSpec {
    const char* id;
    CommandTarget target;
    const char* help;
    // Whether the command reads CommandContext::argument. False, an
    // "argument" in a profile is refused by name the way an out-of-place
    // "target" already is, instead of being accepted and then ignored for
    // ever. The plugin editor commands are the first to set it.
    bool takes_argument = false;
    CommandDomain domain = CommandDomain::Engine;
};

// Everything the interface may name. A key map is validated against this
// table, so a typo in a profile is a load failure rather than a dead key.
//
// Being in this table does not mean this build implements it. The two
// failure modes are deliberately different:
//
//   - a command *not in the table* is a typo, and the key map refuses to load;
//   - a command in the table with no handler registered is NotImplemented,
//     which the interface reports to the operator when the key is pressed.
//
// That split is what lets keymaps/protools.json ship the real Pro Tools
// bindings before the editor they drive exists, without ever letting a key
// silently do nothing.
inline const std::vector<CommandSpec>& command_catalog() {
    static const std::vector<CommandSpec> catalog = {
        // --- transport ---
        // Optional argument: a range to play with pre- and post-roll
        // (parse_play_range()).
        {"transport.play", CommandTarget::None, "Start playback", true},
        {"transport.stop", CommandTarget::None, "Stop the transport"},
        {"transport.toggle_play", CommandTarget::None, "Play, or stop if rolling", true},
        // ADR-0361: the phone's play and stop. Never a take: both are
        // refused while one runs, waits to begin, or is record-ready.
        {"transport.playback_start", CommandTarget::None,
         "Play from the playhead; refused during or before a take"},
        {"transport.playback_stop", CommandTarget::None,
         "Stop a plain playback; refused during or before a take"},
        {"transport.record", CommandTarget::None, "Start recording"},
        // Pro Tools' Record button: the transport goes record-ready and Play
        // starts the take (ADR-0009 update of 2026-11-01, record-ready).
        {"transport.record_ready", CommandTarget::None,
         "Record-ready on or off; Play then starts the take"},
        {"transport.toggle_record", CommandTarget::None,
         "Start recording, or stop and close the take if recording"},
        {"transport.punch", CommandTarget::None,
         "Punch in on the fly while rolling, or punch out and keep rolling"},
        {"transport.return_to_zero", CommandTarget::None,
         "Move the playhead to the session start"},
        // Argument: the frame, decimal (parse_locate_frame()). What marker
        // recall sends; a key may name a fixed frame too.
        {"transport.locate", CommandTarget::None, "Move the playhead to a frame", true},
        {"transport.go_to_end", CommandTarget::None,
         "Move the playhead to the session end"},
        {"transport.rewind", CommandTarget::None, "Rewind"},
        {"transport.fast_forward", CommandTarget::None, "Fast forward"},
        // Optional argument: the selection, as transport.play's, which
        // becomes the loop range when loop playback turns on.
        {"transport.toggle_loop", CommandTarget::None, "Toggle loop playback", true},
        // Pro Tools' Loop Record, a record mode apart from Loop Playback; the
        // same optional selection argument (ADR-0016, update "loop record as
        // a record mode").
        {"transport.toggle_loop_record", CommandTarget::None, "Toggle loop record", true},
        // Logic's Cycle: loop playback and loop record together, over the
        // range already set; with none set, the optional selection argument
        // becomes it, and with neither the command is refused.
        {"transport.toggle_cycle", CommandTarget::None,
         "Toggle cycle: loop playback and loop record together", true},
        // Logic's Set Locators by Selection and Enable Cycle (Cmd+U): the
        // selection, required, becomes the range and both modes turn on.
        {"transport.cycle_selection", CommandTarget::None,
         "Set the cycle area from the selection and turn cycle on", true},
        // The session's punch range (transport.punch), Pro Tools' punch
        // points and Logic's autopunch locators. punch_selection's argument
        // is the selection, "A-B" as transport.play takes it, required. The
        // engine edits the one field on its own document, so a stale replica
        // never sends back a copy of the others (ADR-0016, update "transport
        // settings at the authority").
        {"transport.punch_selection", CommandTarget::None,
         "Set the punch range from the selection", true},
        {"transport.clear_punch", CommandTarget::None, "Clear the punch range"},
        // Argument: the pre-roll or post-roll in frames, as transport.locate
        // takes a frame.
        {"transport.set_pre_roll", CommandTarget::None, "Set the pre-roll", true},
        {"transport.set_post_roll", CommandTarget::None, "Set the post-roll", true},
        // ADR-0043, protocol 48. Pro Tools' Input Only Monitoring against
        // Auto Input, its Pre/Post-Roll switch and its QuickPunch record
        // mode: session settings at the engine, flipped one each.
        {"transport.toggle_input_only", CommandTarget::None,
         "Switch between Auto Input and Input Only monitoring"},
        {"transport.toggle_pre_post_roll", CommandTarget::None,
         "Turn the pre-roll and post-roll on or off"},
        {"transport.toggle_quick_punch", CommandTarget::None,
         "Turn the QuickPunch record mode on or off"},
        // ADR-0020: Pro Tools' Click and Count Off, Logic's Metronome and
        // Count-in.
        {"transport.toggle_click", CommandTarget::None, "Turn the click on or off"},
        {"transport.toggle_count_off", CommandTarget::None,
         "Turn the count-off before a take on or off"},
        // ADR-0355: the click strip, a SetSettings each, outside edit undo
        // like a fader. Arguments in model/click_strip_edit.h.
        {"click.set_level", CommandTarget::None, "Set the click's level in dB", true},
        {"click.toggle_mute", CommandTarget::None, "Mute or unmute the click"},
        {"click.set_output", CommandTarget::None,
         "Route the click to the Master or to device outputs", true},
        {"transport.play_half_speed", CommandTarget::None, "Play at half speed"},
        // ADR-0190 (amends ADR-0033 §4): argument the playback ratio as
        // decimal text, 0.5 to 2.0, "1" resets; pitch follows, as tape.
        // Parsed by api/varispeed.h. Not saved: every session opens at 1.
        {"transport.varispeed", CommandTarget::None, "Set the varispeed ratio", true},

        // --- tracks ---
        {"track.arm", CommandTarget::Track, "Record-arm a track"},
        {"track.disarm", CommandTarget::Track, "Record-disarm a track"},
        {"track.toggle_arm", CommandTarget::Track, "Toggle record arm on a track"},
        {"track.arm_all", CommandTarget::None, "Record-arm every track"},
        // Protocol 42. Argument: empty or "all" (every meter, a few per audio
        // callback), "master", or a track's index, decimal from 0.
        {"meters.reset", CommandTarget::None,
         "Reset the loudness, true-peak and clip readings of one meter or all", true},
        // Protocol 120 (ADR-0354, api/loudness_monitor.h): the monitor tap's
        // strip, "off", "master", "bus:<n>" or "track:<n>"; and its reset.
        {"loudness.monitor.source", CommandTarget::None,
         "Choose the strip the loudness monitor watches", true},
        {"loudness.monitor.reset", CommandTarget::None,
         "Restart the loudness monitor's integrated, range and true-peak readings"},
        // Protocol 135 (ADR-0419, api/balance_analysis.h): the Reference
        // view's live spectra, "on" or "off"; and its averages' reset.
        {"balance.analysis.set", CommandTarget::None,
         "Measure the mix's average spectrum for the loudness monitor's Reference view", true},
        {"balance.analysis.reset", CommandTarget::None,
         "Restart the Reference view's average of the mix"},
        // Protocol 133 (ADR-0394): what the operator hears, never what is
        // bounced or recorded. State in the TransportFlags; saved nowhere.
        {"monitor.toggle_mute", CommandTarget::None,
         "Mute the monitor outputs"},
        {"monitor.toggle_mono", CommandTarget::None,
         "Hear the monitor outputs in mono, or in stereo"},
        {"monitor.toggle_low_latency", CommandTarget::None,
         "Hear monitored inputs directly, past inserts and delay compensation"},
        // Protocol 49. The argument is api/bounce.h's. The reply says only
        // whether the render started; progress and the end are Bounce events.
        {"mix.bounce", CommandTarget::None,
         "Bounce the mix to one stereo file in Bounced Files, offline or in real time", true},
        {"mix.bounce_cancel", CommandTarget::None,
         "Stop the bounce or the stem export that is running"},
        // ADR-0085, no protocol bump: capability mix.stems. The argument is
        // api/stems.h's; progress and the end are Bounce events.
        {"mix.stems", CommandTarget::None,
         "Export stems: one file per track or per output in Bounced Files, offline", true},
        // Protocol 128 (ADR-0356 section 15). The arguments and the status
        // replies are api/finisher_control.h's; Learn is one atomic write.
        {"finisher.status", CommandTarget::None,
         "Read an AS Track Finisher's engine, role, Learn state, latency and per-path status", true},
        {"finisher.learn", CommandTarget::None,
         "Learn an AS Track Finisher Modern (or all of them) in one parameter write; revert=1 restores", true},
        // Plan finisher.role_rack G1, no protocol bump: the argument is
        // api/subset_render.h's; progress and the end are Bounce events.
        {"mix.render_subset", CommandTarget::None,
         "Render chosen strips, or one strip with its sends, offline to a file in Bounced Files", true},
        // Protocol 56 (ADR-0051). The argument is api/render.h's: the track's
        // model id, and for Process Selection its range. The reply says only
        // whether the render started; progress and the end are Render events.
        {"track.freeze", CommandTarget::None,
         "Freeze a track: print it through its plug-in inserts and play the print", true},
        {"track.commit", CommandTarget::None,
         "Commit a track: print it through its plug-in inserts and keep the print", true},
        {"track.process_selection", CommandTarget::None,
         "Process the selected range of a track through its plug-in inserts", true},
        {"track.unfreeze", CommandTarget::None,
         "Unfreeze a track: play its own audio and inserts again", true},
        {"track.render_cancel", CommandTarget::None, "Stop the render in place that is running"},
        {"track.disarm_all", CommandTarget::None, "Record-disarm every track"},
        {"track.toggle_mute", CommandTarget::Track, "Toggle mute on a track"},
        {"track.toggle_solo", CommandTarget::Track, "Toggle solo on a track"},
        {"track.toggle_input_monitor", CommandTarget::Track,
         "Toggle input monitoring on a track"},
        // Protocol 48 (ADR-0043): TrackMix::track_punch, whether the armed
        // track takes part in punch takes.
        {"track.toggle_track_punch", CommandTarget::Track,
         "Toggle whether a track records in punches (TrackPunch)"},
        // Protocol 75 (ADR-0245): TrackMix::record_safe, a document edit the
        // interface makes; the engine refuses to arm a safe track.
        {"track.toggle_record_safe", CommandTarget::Track,
         "Toggle Record Safe on a track: a safe track cannot be record-armed", false,
         CommandDomain::Interface},
        // Protocol 123 (ADR-0371): TrackMix::filters, the strip's high-pass
        // and low-pass; the interface flips one through SetMix. No default
        // key in any shipped profile.
        {"track.hpf.toggle", CommandTarget::Track,
         "Toggle a track's built-in high-pass filter in or out", false,
         CommandDomain::Interface},
        {"track.lpf.toggle", CommandTarget::Track,
         "Toggle a track's built-in low-pass filter in or out", false,
         CommandDomain::Interface},
        // Protocol 132 (ADR-0387): the console strip's top. The argument is
        // the number alone; the interface makes one SetMix of it.
        {"track.hpf.set", CommandTarget::Track,
         "Set a track's high-pass frequency in Hz (20 to 2000) and put the filter in", true,
         CommandDomain::Interface},
        {"track.lpf.set", CommandTarget::Track,
         "Set a track's low-pass frequency in Hz (1000 to 20000) and put the filter in", true,
         CommandDomain::Interface},
        {"track.polarity.toggle", CommandTarget::Track,
         "Invert a track's phase (polarity) at its input, or put it back", false,
         CommandDomain::Interface},
        {"track.trim", CommandTarget::Track,
         "Set a track's input trim in dB (-24 to 24), before its filters and inserts", true,
         CommandDomain::Interface},
        {"track.step_automation_mode", CommandTarget::Track,
         "Step a track's automation mode: Off, Read, Touch, Latch, Write"},
        {"track.select", CommandTarget::Track, "Make a track the selected track"},
        {"track.select_next", CommandTarget::None, "Select the next track down"},
        {"track.select_previous", CommandTarget::None, "Select the next track up"},
        // Pro Tools' Track menu (ADR-0023). New asks how many; the argument
        // is the count. The others act on the track given, or the selected one.
        {"track.new", CommandTarget::None, "New mono audio tracks below the selected one", true},
        // Protocol 98 (ADR-0279). The argument is one or two model track ids,
        // decimal, space apart: the two mono tracks to fold, or the stereo one
        // to split. The engine may refuse with the first cause, held.
        {"track.combine_stereo", CommandTarget::None,
         "Combine two mono audio tracks into one stereo track", true},
        {"track.split_mono", CommandTarget::None,
         "Split a stereo audio track into two mono tracks, panned hard left and right", true},
        {"track.duplicate", CommandTarget::Track,
         "Duplicate a track: its playlist, plug-ins and mix, below it"},
        {"track.delete", CommandTarget::Track, "Delete a track"},
        {"track.move_up", CommandTarget::Track, "Move a track up one row"},
        {"track.move_down", CommandTarget::Track, "Move a track down one row"},
        // Names and colours (ADR-0023, update of 2026-11-02). Rename takes
        // the new name; Colour the palette colour, 1 to 16. Without an
        // argument the window asks: the name dialog, the colour palette.
        {"track.rename", CommandTarget::Track, "Rename a track", true},
        {"track.colour", CommandTarget::Track, "Colour a track from the palette", true},
        // VCA masters and folders (ADR-0048, protocol 46). New makes one of the
        // selected tracks, the argument its name; Delete takes the VCA's name.
        // Dissolve acts on the folder of the track given or the selected one.
        {"vca.new", CommandTarget::None, "Make a VCA master of the selected tracks", true},
        {"vca.delete", CommandTarget::None, "Delete a VCA master by name", true},
        {"folder.new", CommandTarget::None, "Put the selected tracks in a folder", true},
        {"folder.dissolve", CommandTarget::Track, "Dissolve a track's folder"},
        // Mix and edit groups (ADR-0041, protocol 48). New groups the
        // selected tracks, with the optional argument as its name; Dissolve
        // and Suspend act on the group of the track given or the selected
        // one. Suspend toggles: the group stays and links nothing.
        {"group.new", CommandTarget::None, "Group the selected tracks", true},
        {"group.dissolve", CommandTarget::Track, "Dissolve a track's group"},
        {"group.toggle_suspend", CommandTarget::Track, "Suspend or resume a track's group"},
        // On the selected region. Colour "track" wears the track's again.
        {"region.rename", CommandTarget::None, "Rename the selected region", true},
        {"region.colour", CommandTarget::None, "Colour the selected region from the palette",
         true},
        // Clip gain, on the selected region. Gain takes the level in dB and
        // asks for it without one; Up and Down nudge by the argument in dB
        // (1 without); Point sets a gain point at the insertion point, its
        // argument the level in dB on top of the clip's.
        {"clip.gain", CommandTarget::None, "Set the selected clip's gain in dB", true},
        {"clip.gain_up", CommandTarget::None, "Nudge the selected clip's gain up", true},
        {"clip.gain_down", CommandTarget::None, "Nudge the selected clip's gain down", true},
        {"clip.gain_point", CommandTarget::None,
         "Set a gain point on the selected clip at the insertion point", true},
        {"clip.gain_point_remove", CommandTarget::None,
         "Remove the gain point nearest the insertion point"},
        {"clip.gain_line_clear", CommandTarget::None, "Remove the selected clip's gain line"},
        // Tempo editing (ADR-0050), in the interface: the tempo map is session
        // settings sent as a SetSettings. Edit takes "96", "120>90", "x2",
        // "3/4" or "remove" (EditController::edit_tempo) and asks without one;
        // Track shows or hides the tempo track on the Edit window.
        {"tempo.edit", CommandTarget::None, "Edit the tempo map: set, ramp, scale, meter",
         true, CommandDomain::Interface},
        {"tempo.undo", CommandTarget::None, "Undo the last tempo edit", false,
         CommandDomain::Interface},
        {"tempo.redo", CommandTarget::None, "Redo the last undone tempo edit", false,
         CommandDomain::Interface},
        {"tempo.track", CommandTarget::None, "Show or hide the tempo track", false,
         CommandDomain::Interface},
        // Protocol 132 (ADR-0387): how the Edit window draws clips.
        {"view.clip_gain_line", CommandTarget::None,
         "Show or hide the clip gain line on the clips", false, CommandDomain::Interface},
        // The session key (ADR-0247), in the interface: a SetSettings with
        // every AS Tuner's Key and Scale moved to it. Takes "A minor",
        // "Bb major" or "none" and asks without one.
        {"session.key", CommandTarget::None, "Set the session key the tuners follow", true,
         CommandDomain::Interface},
        // The Edit window's Edit pitch entry (ADR-0251, ADR-0143): opens the
        // Note Pitch panel on the selected region, refused with a reason unless
        // it holds pitched, single-voice audio. No key in either profile.
        {"pitch.edit", CommandTarget::None, "Edit the pitch of the selected region", false,
         CommandDomain::Interface},
        {"clip.gain_render", CommandTarget::None,
         "Render the selected clip's gain into a new file"},
        // Clip groups and loops (ADR-0052). Group joins the clips the range
        // selection touches on the selected track, so they move together;
        // Ungroup frees the selected clip's group. Loop repeats the selected
        // clip or group the number of times in the argument (the last count
        // without one); Unloop removes the repeats.
        {"clip.toggle_mute", CommandTarget::None, "Mute or unmute the selected clips"},
        // Opens the panel only: its Apply is tempo.edit's "elastic" words, on
        // the moves the operator accepted there.
        {"clip.warp", CommandTarget::None,
         "Open the Warp panel on the selected clip: ratio, warp markers, or follow another track",
         false, CommandDomain::Interface},
        {"clip.group", CommandTarget::None, "Group the clips in the selected range"},
        {"clip.ungroup", CommandTarget::None, "Ungroup the selected clip's group"},
        {"clip.loop", CommandTarget::None,
         "Loop the selected clip or group (argument: the number of repeats)", true},
        {"clip.unloop", CommandTarget::None, "Remove the repeats of the selected loop"},
        // Sample-level editing (ADR-0052), on the selected range inside the
        // selected clip. Each writes a new file and points the clip at it; the
        // original take is never changed, and undo puts it back. Repair redraws
        // a click from its neighbours; Draw takes "FRAME:LEVEL,..." (the Pencil
        // at sample zoom); Gain and Normalize take dB.
        {"sample.repair", CommandTarget::None, "Repair a click: redraw the selected samples"},
        {"sample.draw", CommandTarget::None,
         "Redraw the selected samples through points (argument: FRAME:LEVEL,...)", true},
        {"sample.silence", CommandTarget::None, "Silence the selected samples"},
        {"sample.reverse", CommandTarget::None, "Reverse the selected samples"},
        {"sample.invert", CommandTarget::None, "Invert the phase of the selected samples"},
        {"sample.gain", CommandTarget::None, "Change the level of the selected samples in dB", true},
        {"sample.normalize", CommandTarget::None,
         "Raise the selected samples to a peak level in dB (0 without an argument)", true},
        {"sample.fade_in", CommandTarget::None, "Fade the selected samples in"},
        {"sample.fade_out", CommandTarget::None, "Fade the selected samples out"},
        // The engine's half: "VERB REGION FROM TO CHANNEL [PARAM]" (see
        // sample_edit.h). The interface builds it from the selection.
        {"sample.edit", CommandTarget::None,
         "Apply a sample edit to a region's range (VERB REGION FROM TO CHANNEL [PARAM])", true},
        // Elastic audio (ADR-0136): the region is stretched offline into a
        // new file and repointed, one undo step; the grammar is api/elastic.h.
        // Only an engine announcing the audio.elastic capability runs it.
        {"audio.elastic", CommandTarget::None,
         "Stretch a region into a new file (REGION ALGORITHM ratio=|warp=|quantize=)", true},
        // The track's playlist selector (ADR-0026), on the track given or the
        // selected one. Choose takes the playlist's name; Rename the new name,
        // and asks for it without one.
        {"track.playlist_new", CommandTarget::Track, "New empty playlist on a track, made active"},
        {"track.playlist_duplicate", CommandTarget::Track,
         "Duplicate a track's active playlist, the copy made active"},
        {"track.playlist_choose", CommandTarget::Track, "Make a track's named playlist active",
         true},
        {"track.playlist_rename", CommandTarget::Track, "Rename a track's active playlist", true},
        {"track.playlist_delete_unused", CommandTarget::Track,
         "Delete a track's playlists other than the active one"},

        // --- edit modes (ADR-0004: workflow, reproduced deliberately) ---
        {"edit.mode.shuffle", CommandTarget::None, "Shuffle edit mode",
         false, CommandDomain::Interface},
        {"edit.mode.slip", CommandTarget::None, "Slip edit mode",
         false, CommandDomain::Interface},
        {"edit.mode.spot", CommandTarget::None, "Spot edit mode",
         false, CommandDomain::Interface},
        {"edit.mode.grid", CommandTarget::None, "Grid edit mode",
         false, CommandDomain::Interface},
        {"edit.mode.next", CommandTarget::None, "Cycle through the edit modes",
         false, CommandDomain::Interface},

        // --- tools ---
        {"tool.smart", CommandTarget::None, "Smart Tool",
         false, CommandDomain::Interface},
        {"tool.zoom", CommandTarget::None, "Zoomer tool",
         false, CommandDomain::Interface},
        {"tool.trim", CommandTarget::None, "Trim tool",
         false, CommandDomain::Interface},
        {"tool.select", CommandTarget::None, "Selector tool",
         false, CommandDomain::Interface},
        {"tool.grab", CommandTarget::None, "Grabber tool",
         false, CommandDomain::Interface},
        {"tool.scrub", CommandTarget::None, "Scrubber tool",
         false, CommandDomain::Interface},
        {"tool.pencil", CommandTarget::None, "Pencil tool",
         false, CommandDomain::Interface},
        {"tool.next", CommandTarget::None, "Cycle through the tools",
         false, CommandDomain::Interface},
        // Sub-modes of the Trim and Grabber tools (ADR-0376); each also picks its tool.
        {"tool.trim.standard", CommandTarget::None, "Trim tool, Standard: move an edge",
         false, CommandDomain::Interface},
        {"tool.trim.tce", CommandTarget::None,
         "Trim tool, Stretch (TCE): drag a clip's end to change its length by an elastic ratio",
         false, CommandDomain::Interface},
        {"tool.trim.loop", CommandTarget::None,
         "Trim tool, Loop: drag a clip's end past itself to repeat it",
         false, CommandDomain::Interface},
        {"tool.grab.time", CommandTarget::None, "Grabber tool, Time: move a clip in time",
         false, CommandDomain::Interface},
        {"tool.grab.separation", CommandTarget::None,
         "Grabber tool, Separation: drag a range inside a clip to separate it",
         false, CommandDomain::Interface},
        {"tool.grab.object", CommandTarget::None,
         "Grabber tool, Object: pick clips on several tracks and move them together",
         false, CommandDomain::Interface},
        {"tool.mode.next", CommandTarget::None,
         "Cycle the Trim or Grabber tool's sub-mode",
         false, CommandDomain::Interface},

        // --- zoom ---
        {"zoom.in", CommandTarget::None, "Zoom in horizontally",
         false, CommandDomain::Interface},
        {"zoom.out", CommandTarget::None, "Zoom out horizontally",
         false, CommandDomain::Interface},
        {"zoom.vertical_in", CommandTarget::None, "Zoom in vertically",
         false, CommandDomain::Interface},
        {"zoom.vertical_out", CommandTarget::None, "Zoom out vertically",
         false, CommandDomain::Interface},
        {"zoom.toggle", CommandTarget::None, "Toggle between two zoom states",
         false, CommandDomain::Interface},
        {"zoom.fit_session", CommandTarget::None, "Fit the session in the window",
         false, CommandDomain::Interface},
        {"zoom.fit_selection", CommandTarget::None, "Fit the selection in the window",
         false, CommandDomain::Interface},
        {"zoom.preset", CommandTarget::None,
         "Go to a zoom preset (argument: 1 to 5; \"2 store\" keeps the zoom shown as preset 2)",
         true, CommandDomain::Interface},

        // --- nudge ---
        {"nudge.forward", CommandTarget::None, "Nudge forward by the nudge value"},
        {"nudge.back", CommandTarget::None, "Nudge back by the nudge value"},
        {"nudge.value.next", CommandTarget::None, "Cycle the nudge value (ADR-0149)"},

        // --- edit operations ---
        {"edit.undo", CommandTarget::None, "Undo"},
        {"edit.redo", CommandTarget::None, "Redo"},
        {"edit.cut", CommandTarget::None, "Cut"},
        {"edit.copy", CommandTarget::None, "Copy"},
        {"edit.paste", CommandTarget::None, "Paste"},
        {"edit.clear", CommandTarget::None, "Clear the selection"},
        {"automation.write_selection", CommandTarget::None,
         "Write the track's current fader or pan flat across the selected automation range",
         false, CommandDomain::Interface},
        {"automation.snapshot", CommandTarget::None,
         "Add a breakpoint at the insertion point holding the track's current fader or pan",
         false, CommandDomain::Interface},
        {"automation.thin", CommandTarget::None,
         "Thin the selected automation range to the fewest breakpoints that keep its shape",
         false, CommandDomain::Interface},
        {"automation.dip", CommandTarget::None,
         "Automation Dip: lower or raise the volume of every selected track across the range, "
         "relative to its automation (ADR-0363)",
         false, CommandDomain::Interface},
        {"automation.dip.repeat", CommandTarget::None,
         "Repeat the last Automation Dip on the current range",
         false, CommandDomain::Interface},
        {"automation.lane_zoom_in", CommandTarget::None,
         "Automation lane: show a narrower window of values (ADR-0364)",
         false, CommandDomain::Interface},
        {"automation.lane_zoom_out", CommandTarget::None,
         "Automation lane: show a wider window of values (ADR-0364)",
         false, CommandDomain::Interface},
        {"automation.lane_fit", CommandTarget::None,
         "Automation lane: fit the window to the lane's breakpoints (ADR-0364)",
         false, CommandDomain::Interface},
        {"automation.clear_lane", CommandTarget::Track,
         "Clear the whole automation lane (argument: its index, 0 Volume, 1 Pan, 2 Volume Trim) "
         "on the track, one undo step (ADR-0372)",
         false, CommandDomain::Interface},
        {"automation.clear_track", CommandTarget::Track,
         "Clear every automation lane of the track, one undo step (ADR-0372)",
         false, CommandDomain::Interface},
        {"automation.toggle_follows_edit", CommandTarget::None,
         "Automation Follows Edit: a region moved or cleared takes its automation along",
         false, CommandDomain::Interface},
        {"edit.move_range_down", CommandTarget::None,
         "Move the selected time range to the track below, at the same time (ADR-0368)",
         false, CommandDomain::Interface},
        {"edit.move_range_up", CommandTarget::None,
         "Move the selected time range to the track above, at the same time (ADR-0368)",
         false, CommandDomain::Interface},
        {"edit.copy_range_down", CommandTarget::None,
         "Copy the selected time range to the track below, at the same time (ADR-0368)",
         false, CommandDomain::Interface},
        {"edit.copy_range_up", CommandTarget::None,
         "Copy the selected time range to the track above, at the same time (ADR-0368)",
         false, CommandDomain::Interface},
        {"edit.duplicate", CommandTarget::None, "Duplicate the selection"},
        {"edit.repeat", CommandTarget::None, "Repeat the selection"},
        {"edit.insert_time", CommandTarget::None,
         "Insert time: open the selected range at its start on the selected tracks, moving "
         "later regions, automation and markers"},
        {"edit.delete_time", CommandTarget::None,
         "Delete time: take the selected range out on the selected tracks, closing up regions, "
         "automation and markers"},
        {"edit.spot", CommandTarget::None,
         "Spot the selected region to a start time typed in the main counter's format", true},
        {"edit.select_all", CommandTarget::None, "Select all"},
        {"edit.trim_start_to_insertion", CommandTarget::None,
         "Trim the region start to the insertion point"},
        {"edit.trim_end_to_insertion", CommandTarget::None,
         "Trim the region end to the insertion point"},
        {"edit.trim_to_selection", CommandTarget::None,
         "Trim the clips under the selected range to it, removing what is outside"},
        {"edit.insert_silence", CommandTarget::None,
         "Silence the selected range; in Shuffle, open it as silence"},
        {"edit.separate_at_selection", CommandTarget::None,
         "Separate the region at the selection"},
        {"edit.heal_separation", CommandTarget::None, "Heal a separation"},
        {"edit.consolidate", CommandTarget::None, "Consolidate the selection"},
        {"edit.strip_silence", CommandTarget::None,
         "Remove quiet stretches from the selected regions "
         "(argument: threshold dB, minimum silence ms, start pad ms, end pad ms)",
         true},
        // Edit > Sync Tracks (ADR-0353): opens the window that aligns every
        // track to the reference. Opening it changes nothing; Apply there is
        // one undoable edit.
        {"edit.sync_tracks", CommandTarget::None,
         "Open Sync Tracks: align every track to the reference in time", false,
         CommandDomain::Interface},
        {"edit.fade_to_start", CommandTarget::None,
         "Fade from the region start to the insertion point"},
        {"edit.fade_to_end", CommandTarget::None,
         "Fade from the insertion point to the region end"},
        {"edit.fade_selection", CommandTarget::None, "Fade or crossfade the selection"},
        // The Fades dialog. Without an argument it asks, opened on what the
        // selection would fade; "<shape> <ms> <align>" (equal_power 120 post)
        // makes it. Remove takes away the fade or crossfade the selection spans.
        {"edit.fades", CommandTarget::None, "Fades: shape, length and alignment of a fade or crossfade",
         true},
        {"edit.fades_remove", CommandTarget::None, "Remove the fade or crossfade the selection spans"},

        // --- markers (Pro Tools' Memory Locations) ---
        // A marker is session state, an undoable AddMarker. Stopped, the
        // window asks for its name first and the name comes back as the
        // argument, as edit.repeat's count does; rolling, it is named at
        // once, so the take is not interrupted by a dialog.
        {"marker.add", CommandTarget::None, "Add a marker, or a selection marker over a range"},
        // Recall goes to the existing locator the way a click on the Memory
        // Locations row does, so it is the interface's own (ADR-0295). The
        // argument is the row's 1-based number as decimal text, typed on the
        // keypad inside a key sequence ("numpad_period <digits> numpad_period").
        {"marker.recall", CommandTarget::None, "Recall the memory location with this number", true,
         CommandDomain::Interface},

        // --- edit cursor navigation (ADR-0295) ---
        // Moving the insertion point is how the operator looks at the session,
        // not an edit of it: nothing is saved, nothing is undone.
        {"edit.cursor_next_clip_boundary", CommandTarget::None,
         "Move the edit cursor to the next clip start or end", false, CommandDomain::Interface},
        {"edit.cursor_prev_clip_boundary", CommandTarget::None,
         "Move the edit cursor to the previous clip start or end", false,
         CommandDomain::Interface},
        {"edit.extend_next_clip_boundary", CommandTarget::None,
         "Extend the selection to the next clip start or end", false, CommandDomain::Interface},
        {"edit.extend_prev_clip_boundary", CommandTarget::None,
         "Extend the selection back to the previous clip start or end", false,
         CommandDomain::Interface},
        {"edit.extend_to_start", CommandTarget::None,
         "Extend the selection back to the session start", false, CommandDomain::Interface},
        {"edit.extend_to_end", CommandTarget::None, "Extend the selection to the session end",
         false, CommandDomain::Interface},
        {"edit.toggle_snap", CommandTarget::None,
         "Snap drags to the grid outside Grid mode as well", false, CommandDomain::Interface},

        // --- take lanes and comping (ADR-0031, ADR-0049) ---
        // Showing the lanes is how the operator looks at a track, so it is the
        // interface's own; the others are edits of the session (compounds of
        // the operations the model has), run by the window as Cut is.
        {"comp.toggle_lanes", CommandTarget::Track,
         "Show or hide the track's take lanes (its other playlists)", false,
         CommandDomain::Interface},
        {"comp.toggle_quick_swipe", CommandTarget::None,
         "Quick Swipe: a swipe on a take lane copies at once, with short crossfades", false,
         CommandDomain::Interface},
        {"comp.copy_to_main", CommandTarget::None,
         "Copy the range selected on a take lane to the main playlist"},
        {"comp.new", CommandTarget::Track,
         "New comp: an empty playlist to swipe the best takes into; the takes show as lanes"},

        // --- recovered takes (session-format.md, "Crash recovery") ---
        // The answers to a RecoveryOffer: what the engine found on disk and
        // the open session does not name is placed, or left where it is.
        {"session.place_recovered", CommandTarget::None,
         "Place the recovered takes where they were recorded"},
        {"session.leave_recovered", CommandTarget::None,
         "Leave the recovered takes in Audio Files, off the timeline"},

        // --- consolidate (ADR-0031 §6, protocol 63) ---
        // The argument is api/consolidate_argument.h's. The reply says only
        // whether the render started; progress and the end are Consolidate
        // events. The interface's own edit.consolidate is the key; this is
        // what it sends.
        {"session.consolidate", CommandTarget::None,
         "Render a range of a track's playlist to one file and replace the range with it", true},
        {"session.consolidate_cancel", CommandTarget::None,
         "Stop the consolidate render that is running"},

        // --- the round trip (ADR-0019, update of 2026-10-26) ---
        // Argument: "OUT:IN", the output and input port numbers from 1
        // (parse_latency_ports()), which the operator has cabled together.
        {"latency.measure", CommandTarget::None,
         "Measure the round trip through a cable from an output to an input", true},
        {"latency.cancel", CommandTarget::None, "Stop the round-trip measurement"},
        // Argument: the frames, decimal, as transport.locate's.
        {"latency.set", CommandTarget::None, "Set the round trip by hand", true},

        // --- LTC sync (ADR-0124, amendment of 2026-11-15; protocol 97) ---
        // Argument: "off", "chase <rate> in=<n>" or "generate <rate> out=<n>"
        // (api/ltc_sync.h). The outcome stands in the LtcSync event.
        {"sync.ltc.set", CommandTarget::None, "Chase or generate LTC timecode", true},

        // --- plugins (ADR-0012 §8) ---
        {"plugin.rescan", CommandTarget::None, "Scan the installed plugins again"},
        // Argument: "<lv2|vst3> <id>", the id as the catalog names it. A
        // blocked plug-in is never run, probed or offered (ADR-0012,
        // amendment of 2026-11-03); the list is kept across starts.
        {"plugin.block", CommandTarget::None, "Never run this plug-in", true},
        {"plugin.unblock", CommandTarget::None, "Allow a blocked plug-in again", true},
        // Protocol 73 (ADR-0088, api/plugin_editor.h). Argument: the slot,
        // 0..9 (A..J), alone: editors are parentless toplevels, so no parent
        // window is named. The reply says whether a host was asked; the
        // outcome is a PluginEditor event.
        {"plugin.editor.open", CommandTarget::Track, "Open a plugin's own editor", true},
        {"plugin.editor.close", CommandTarget::Track, "Close a plugin's own editor", true},
        // --- the audio device (ADR-0248, protocol 78, api/audio_device.h) ---
        {"audio.device.list", CommandTarget::None, "List the audio devices again"},
        // Argument: the device id as the list names it; "" for the default.
        {"audio.device.select", CommandTarget::None, "Move the stream to another audio device",
         true},
        // api/audio_output.h. Argument: a device id with playback channels;
        // "" to follow the device recorded from.
        {"audio.output.select", CommandTarget::None, "Play through another audio device", true},
        // --- two or more interfaces (ADR-0289, protocol 101, api/device_set.h) ---
        // Only an engine announcing audio.device_set runs them; the outcome
        // stands in the DeviceSet event. Argument: a unit key.
        {"devices.list", CommandTarget::None, "List the audio interfaces again"},
        {"devices.set_master", CommandTarget::None, "Make an interface the clock master", true},
        {"devices.measure_latency", CommandTarget::None, "Measure an interface's round trip",
         true},
        // --- the loop preview (ADR-0260, protocol 88, api/loop_preview.h) ---
        // Only an engine announcing the loop.preview capability runs them.
        // Argument: encode_loop_preview_argument().
        {"loop.preview.start", CommandTarget::None, "Audition a loop", true},
        {"loop.preview.stop", CommandTarget::None, "Stop auditioning a loop"},
        // --- the engine's sample rate (ADR-0270, protocol 92, api/engine_rate.h) ---
        // Argument: the rate in Hz. Ok: the engine restarts at it.
        {"engine.rate.switch", CommandTarget::None, "Restart the engine at another sample rate",
         true},
        // --- a plugin editor's live graphs (ADR-0272, protocol 95,
        // api/plugin_graphs.h). Argument: the insert's model id. ---
        {"plugin.graph.watch", CommandTarget::None, "Compute an insert's spectrum for its editor", true},
        {"plugin.graph.unwatch", CommandTarget::None, "Stop computing an insert's spectrum", true},
        {"plugin.retry", CommandTarget::Track,
         "Start a track's plugin chain again after it was left down"},
        // --- the Mix Assistant (ADR-0307, protocol 106, api/mix_assist.h) ---
        // Only an engine announcing mix.assist runs them; the reply's message
        // carries the plan or the features.
        {"mix.plan.propose", CommandTarget::None, "Propose a mix plan from the native planners",
         true},
        {"mix.features", CommandTarget::None, "Describe the session's mix as measurements"},
        {"mix.plan.apply", CommandTarget::None, "Apply a mix plan's checked steps as one undo",
         true},
        // ADR-0347, protocol 114, api/mix_plan_ab.h: only with mix.ab_match.
        {"mix.plan.ab", CommandTarget::None,
         "Hear the mix with or without a plan at matched loudness", true},
        // Protocol 116 (ADR-0349, api/refx_style.h): a reference style's
        // numbers, so mix.plan.propose may name it as refx:<tag>.
        {"mix.refx.register", CommandTarget::None,
         "Register a reference style measured from a reference mix", true},
        // --- the mix agent's session (ADR-0337, protocol 110,
        // api/agent_control.h). Only an engine announcing agent.control
        // runs them, for a client holding the per-launch token. ---
        {"agent.begin", CommandTarget::None, "Open the mix agent's session", true},
        {"agent.read", CommandTarget::None, "Read the mix agent's staged session", true},
        {"agent.apply", CommandTarget::None, "Stage a mix agent change", true},
        {"agent.diff", CommandTarget::None, "List the mix agent's staged changes", true},
        {"agent.measure", CommandTarget::None, "Measure the mix agent's staged session", true},
        {"agent.note", CommandTarget::None, "Record the mix agent's reason", true},
        {"agent.commit", CommandTarget::None, "Apply the mix agent's changes as one undo", true},
        {"agent.rollback", CommandTarget::None, "Discard the mix agent's changes", true},
        {"agent.approve", CommandTarget::None, "Apply the mix agent's reviewed changes", true},
        {"agent.reject", CommandTarget::None, "Discard the mix agent's reviewed changes", true},
        // ADR-0380 item 9 (api/agent_operator.h): how the next jobs run.
        {"agent.choice", CommandTarget::None, "Choose how the mix agent's next jobs run", true},
        // Protocol 111 (ADR-0341): a non-document command the agent runs.
        {"agent.command", CommandTarget::None, "Run a command for the mix agent", true},
        // Protocol 112 (ADR-0343, api/about.h): only an engine announcing
        // "about" runs it; the reply's message is the about.info text.
        {"about.get", CommandTarget::None, "Say which version and build the engine runs"},
        // Protocol 129 (api/latency_report.h): a read; the reply's message is
        // the report's JSON, the playing plan's compensation and each
        // insert's latency as the state block publishes them.
        {"latency.report", CommandTarget::None,
         "Say the delay compensation and each insert's latency by number"},
        // Protocol 113 (ADR-0345, api/plugin_files.h): only an engine
        // announcing "plugin.files" runs them; the argument and the reply are
        // the texts that header defines.
        {"plugin.file.set", CommandTarget::None, "Load a file into a plug-in's file slot", true},
        {"plugin.file.get", CommandTarget::None, "Say which files a plug-in's slots hold"},
        // Protocol 121 (ADR-0358, api/unused_media.h): only an engine
        // announcing "session.unused_media" runs them; arguments and replies
        // are the texts that header defines.
        {"session.unused.scan", CommandTarget::None, "List the audio files no reader uses"},
        {"session.unused.page", CommandTarget::None,
         "Read the next page of the unused audio list", true},
        {"session.unused.remove", CommandTarget::None,
         "Move scanned unused audio into the session trash", true},
        {"session.trash.list", CommandTarget::None, "List the session trash's batches"},
        {"session.trash.restore", CommandTarget::None,
         "Put a session trash batch back where it was", true},
        {"session.trash.purge", CommandTarget::None,
         "Delete the named session trash batches for good", true},
        // ADR-0358's interface side: the dialog, the trash window, and the
        // tracks nothing uses deleted as one undoable track delete.
        {"session.remove_unused_audio", CommandTarget::None,
         "Open Remove Unused Audio: preview and move unused files to the session trash", false,
         CommandDomain::Interface},
        {"window.session_trash", CommandTarget::None, "Show or hide the Session Trash window",
         false, CommandDomain::Interface},
        {"edit.remove_unused_tracks", CommandTarget::None,
         "Delete every track with no clip, armed input, send or automation", false,
         CommandDomain::Interface},

        // --- keyboard focus ---
        // Pro Tools' Commands Keyboard Focus: whether the single-letter
        // bindings a profile marks "focus": "commands" run. Which keys mean
        // what is the interface's, never the session's.
        {"focus.commands", CommandTarget::None, "Toggle Commands Keyboard Focus",
         false, CommandDomain::Interface},

        // --- insert slots, from the keyboard ---
        // The slot cursor is the interface's own (which of A..J the next key
        // acts on); the inserts themselves are session state the interface
        // edits through the document, one undo step each except bypass, which
        // is mix state (ADR-0012 section 6.3). Target: the strip, as every
        // track command; none means the selected track.
        {"slot.next", CommandTarget::Track, "Move the insert cursor to the next slot",
         false, CommandDomain::Interface},
        {"slot.previous", CommandTarget::Track, "Move the insert cursor to the previous slot",
         false, CommandDomain::Interface},
        {"slot.browse", CommandTarget::Track, "Choose a plug-in for the insert slot",
         false, CommandDomain::Interface},
        {"slot.bypass", CommandTarget::Track, "Bypass or restore the insert in the slot",
         false, CommandDomain::Interface},
        {"slot.remove", CommandTarget::Track, "Remove the insert in the slot",
         false, CommandDomain::Interface},
        {"slot.editor", CommandTarget::Track, "Open or close the insert's own editor",
         false, CommandDomain::Interface},
        {"slot.move_up", CommandTarget::Track, "Move the insert one place earlier in the chain",
         false, CommandDomain::Interface},
        {"slot.move_down", CommandTarget::Track, "Move the insert one place later in the chain",
         false, CommandDomain::Interface},
        {"slot.compare", CommandTarget::Track, "Switch the insert between its A and B settings",
         false, CommandDomain::Interface},

        // --- windows ---
        {"window.toggle_mix_edit", CommandTarget::None,
         "Switch between the Edit and Mix windows"},
        // How the operator looks at the session, not the session: the
        // interface's own, so no engine is asked to run it.
        {"window.transport", CommandTarget::None, "Show or hide the Transport window",
         false, CommandDomain::Interface},
        // Pro Tools' Window > Undo History: a view of the history. The undo
        // and redo it sends are edit.undo's and edit.redo's.
        {"window.undo_history", CommandTarget::None, "Show or hide the Undo History window",
         false, CommandDomain::Interface},
        // Pro Tools' Window > Memory Locations: a view of the markers. What
        // it changes goes through marker operations, undoable like any edit.
        {"window.memory_locations", CommandTarget::None,
         "Show or hide the Memory Locations window", false, CommandDomain::Interface},
        // Logic's Event List, for the automation points of one lane of the
        // selected track. What it changes goes through EditAutomation, undoable.
        {"window.event_list", CommandTarget::None,
         "Show or hide the automation Event List window", false, CommandDomain::Interface},
        // Track view (ADR-0106): how tall a track's row is and whether it is
        // shown. The operator's look at the session, kept by the interface per
        // session id; the engine is not asked. track.height takes the preset
        // name mini, small, medium, large, jumbo or extreme (and, as words,
        // up, down and fit). The three below are those words under ids of
        // their own (ADR-0351), so a key map binds a command, not an argument;
        // without a target each acts on the selected tracks.
        {"track.height", CommandTarget::Track, "Set a track's row height to a preset",
         true, CommandDomain::Interface},
        {"track.height_up", CommandTarget::Track, "Make the selected tracks one height taller",
         false, CommandDomain::Interface},
        {"track.height_down", CommandTarget::Track, "Make the selected tracks one height smaller",
         false, CommandDomain::Interface},
        {"track.height_fit", CommandTarget::Track,
         "Fit the selected tracks in the height of the track area", false, CommandDomain::Interface},
        {"track.hide", CommandTarget::Track, "Hide a track from the Edit and Mix windows",
         false, CommandDomain::Interface},
        {"track.show_all", CommandTarget::None, "Show every hidden track again",
         false, CommandDomain::Interface},
        {"window.tracks_list", CommandTarget::None, "Show or hide the Tracks list window",
         false, CommandDomain::Interface},
        // The Edit window's Groups list (Pro Tools' left column), shown or
        // folded to its rail at any window width.
        {"window.groups_list", CommandTarget::None, "Show or hide the Groups list",
         false, CommandDomain::Interface},
        // Setup > Latency: measures and sets the round trip through the
        // latency.* commands.
        {"window.latency", CommandTarget::None, "Show or hide the Latency window",
         false, CommandDomain::Interface},
        // The Loops panel (ADR-0163): tagged loops from the loop folders, with
        // audition and Insert. What Insert changes goes through an Import.
        {"window.loops", CommandTarget::None, "Show or hide the Loops window",
         false, CommandDomain::Interface},
        // Step Sequencer (ADR-0169): the drum-machine grid, opened from Edit.
        {"window.step_sequencer", CommandTarget::None,
         "Show or hide the Step Sequencer window", false, CommandDomain::Interface},
        // File > Bounce Mix…: the dialog that sends mix.bounce.
        {"window.bounce", CommandTarget::None, "Show or hide the Bounce Mix window",
         false, CommandDomain::Interface},
        // File > Drum Kits (ADR-0400): kits from hit files or cut from a song.
        {"window.drum_kits", CommandTarget::None, "Open the Drum Kit Maker",
         false, CommandDomain::Interface},
        // Setup > Preferences: the operator's own defaults, kept per machine
        // by the interface; the engine is not asked.
        {"window.preferences", CommandTarget::None, "Show or hide the Preferences window",
         false, CommandDomain::Interface},
        // Pro Tools' Window > Configuration and Logic's screensets: which
        // windows are open and where, in nine numbered slots. The argument
        // is the slot, 1 to 9. The panel lists the slots.
        {"window.configurations", CommandTarget::None,
         "Show or hide the Window Configurations list", false, CommandDomain::Interface},
        {"window.config_store", CommandTarget::None,
         "Store the open windows and their places in a numbered window configuration", true,
         CommandDomain::Interface},
        {"window.config_recall", CommandTarget::None,
         "Recall a numbered window configuration", true, CommandDomain::Interface},

        // --- application ---
        {"app.save", CommandTarget::None, "Save the session"},
        // Pro Tools' File > Save As and Save Copy In (ModelAction::SaveAs):
        // the interface asks for the name, so the argument is the window's.
        {"app.save_as", CommandTarget::None, "Save the session under a new name and go on in it"},
        {"app.save_copy_in", CommandTarget::None, "Save a copy of the session; stay in this one"},
        // Pro Tools' File > Save As Template and New Session's "Create From
        // Template" (ADR-0030 §3). The interface's: it asks for the name or
        // shows the templates, then writes through ModelAction::SaveAs and
        // Load, which the engine already runs.
        {"app.save_as_template", CommandTarget::None,
         "Save the session's setup, without its audio, as a template", false,
         CommandDomain::Interface},
        {"app.new_from_template", CommandTarget::None,
         "Show the templates to start a new session from one", false, CommandDomain::Interface},
        // Pro Tools' File > Import > Audio (ui.editing.import): the window
        // shows the file browser; the copy and the placement go through
        // operations the engine already runs (AddSource, AddTrack, PlaceRegion).
        {"session.import_audio", CommandTarget::None,
         "Show the browser to import audio files into the session as new tracks", false,
         CommandDomain::Interface},
        {"app.quit", CommandTarget::None, "Leave the engine",
         false, CommandDomain::Interface},
    };
    return catalog;
}

inline const CommandSpec* find_command(const std::string& id) {
    for (const auto& spec : command_catalog()) {
        if (id == spec.id) return &spec;
    }
    return nullptr;
}

// Whether `id` is a catalog command the engine runs. False for an id not in
// the catalog at all.
inline bool is_engine_command(const std::string& id) {
    const CommandSpec* spec = find_command(id);
    return spec != nullptr && spec->domain == CommandDomain::Engine;
}

// The commands that start a take or set up the one a later press starts:
// transport.record, toggle_record and punch start it (the engine's
// starts_a_take()); record_ready arms it, after which Play is the take
// (ADR-0009 update of 2026-11-01); punch_selection and toggle_loop_record
// choose how the next take records. One list, so a window that must keep
// every take out of a folder (ADR-0030 §3) refuses them all, and a new
// command that starts one is added here and covered there.
inline const std::vector<std::string>& take_commands() {
    static const std::vector<std::string> ids = {
        "transport.record",          "transport.toggle_record",   "transport.punch",
        "transport.record_ready",    "transport.punch_selection", "transport.toggle_loop_record",
        "transport.toggle_quick_punch", "transport.toggle_pre_post_roll",
    };
    return ids;
}

inline bool is_take_command(const std::string& id) {
    for (const std::string& t : take_commands()) {
        if (t == id) return true;
    }
    return false;
}

// The last frame transport.locate moves to. Past the session end is a
// playhead over silence, as in Pro Tools, and is allowed; this bound keeps
// the reader's window arithmetic, in int64_t frames, far from overflow. At
// 192 kHz it is over 46 years.
constexpr uint64_t kMaxLocateFrame = uint64_t{1} << 48;

// transport.locate's argument: decimal digits only, no sign, no space. Out
// of range is refused, not clamped: a marker past the bound is a corrupt
// document, and moving somewhere else would hide it.
inline bool parse_locate_frame(const std::string& argument, uint64_t& frame,
                               std::string& why) {
    if (!argument.empty() && argument[0] == '-') {
        why = "a frame cannot be negative: " + argument;
        return false;
    }
    if (argument.empty()) {
        why = "no frame given to locate to";
        return false;
    }
    uint64_t f = 0;
    for (const char c : argument) {
        if (c < '0' || c > '9') {
            why = "\"" + argument + "\" is not a frame";
            return false;
        }
        f = f * 10 + static_cast<uint64_t>(c - '0');
        // Checked per digit, so a long argument stops before it wraps.
        if (f > kMaxLocateFrame) {
            why = "frame " + argument + " is past the last frame the timeline holds (" +
                  std::to_string(kMaxLocateFrame) + ")";
            return false;
        }
    }
    frame = f;
    return true;
}

// The optional argument of transport.play and transport.toggle_play: the
// range to play, "A-B" in frames, A before B, each as transport.locate
// takes a frame. The interface sends its timeline selection this way, and
// the engine adds the session's pre-roll and post-roll around it.
inline bool parse_play_range(const std::string& argument, uint64_t& from, uint64_t& to,
                             std::string& why) {
    const std::size_t dash = argument.find('-');
    std::string ignored;
    if (dash == std::string::npos ||
        !parse_locate_frame(argument.substr(0, dash), from, ignored) ||
        !parse_locate_frame(argument.substr(dash + 1), to, ignored) || to <= from) {
        why = "\"" + argument + "\" is not a range to play; give it as A-B in frames, A before B";
        return false;
    }
    return true;
}

// latency.measure's argument: "OUT:IN", each a port number from 1, as
// --measure-latency takes them. Whether the ports exist is the probe's to
// say (LatencyStatus::NoPort), since only the engine knows its ports.
inline bool parse_latency_ports(const std::string& argument, uint32_t& output, uint32_t& input,
                                std::string& why) {
    const std::size_t colon = argument.find(':');
    uint64_t out = 0;
    uint64_t in = 0;
    std::string ignored;
    if (colon == std::string::npos ||
        !parse_locate_frame(argument.substr(0, colon), out, ignored) ||
        !parse_locate_frame(argument.substr(colon + 1), in, ignored) || out == 0 || in == 0 ||
        out > 0xFFFFu || in > 0xFFFFu) {
        why = "\"" + argument +
              "\" is not a cable to measure; give it as OUT:IN, port numbers from 1";
        return false;
    }
    output = static_cast<uint32_t>(out);
    input = static_cast<uint32_t>(in);
    return true;
}

// What a command was invoked with. Commands that do not take a target ignore
// all of it. A negative target means none was given -- never track 0 -- and
// with no selection in this build a track command then has nothing to act on.
struct CommandContext {
    int target = -1;
    std::string argument;  // free-form, for the few commands that need a value

    bool has_target() const { return target >= 0; }
};

// Returns false when the command could not do its job, which the interface
// reports. It must never block: this runs on the GUI thread.
using CommandHandler = std::function<bool(const CommandContext&)>;
// The same, for a handler that can say why it refused. "The command failed"
// tells an operator nothing; "arming cannot change during a take" tells them
// what to do. `why` is left empty on success.
using ExplainingHandler =
    std::function<bool(const CommandContext&, std::string& why)>;

enum class DispatchResult {
    Ok,
    UnknownCommand,   // not in the catalog at all; a key map should never
                      // produce this, because loading validates first
    NotImplemented,   // in the catalog, nothing wired up in this build
    Failed,           // the handler ran and said no
};

inline const char* dispatch_result_text(DispatchResult r) {
    switch (r) {
        case DispatchResult::Ok: return "ok";
        case DispatchResult::UnknownCommand: return "no such command";
        case DispatchResult::NotImplemented: return "not implemented in this build";
        case DispatchResult::Failed: return "the command failed";
    }
    return "unknown";
}

class CommandRegistry {
public:
    // Fails if id is not in the catalog, so a handler for a misspelled
    // command is caught at startup instead of never firing.
    bool install(const std::string& id, CommandHandler handler) {
        return install(id, ExplainingHandler(
                               [h = std::move(handler)](const CommandContext& ctx,
                                                        std::string&) {
                                   return h(ctx);
                               }));
    }
    bool install(const std::string& id, ExplainingHandler handler) {
        if (find_command(id) == nullptr) return false;
        handlers_[id] = std::move(handler);
        return true;
    }

    bool implemented(const std::string& id) const {
        return handlers_.find(id) != handlers_.end();
    }

    std::size_t implemented_count() const { return handlers_.size(); }

    // `why` is the handler's reason when the result is Failed, and may be
    // empty if it gave none; dispatch_result_text() is the fallback.
    DispatchResult dispatch(const std::string& id, const CommandContext& ctx,
                            std::string& why) const {
        why.clear();
        if (find_command(id) == nullptr) return DispatchResult::UnknownCommand;
        const auto it = handlers_.find(id);
        if (it == handlers_.end()) return DispatchResult::NotImplemented;
        if (it->second(ctx, why)) {
            why.clear();
            return DispatchResult::Ok;
        }
        return DispatchResult::Failed;
    }

    DispatchResult dispatch(const std::string& id, const CommandContext& ctx) const {
        std::string why;
        return dispatch(id, ctx, why);
    }

    DispatchResult dispatch(const std::string& id) const {
        return dispatch(id, CommandContext{});
    }

private:
    std::unordered_map<std::string, ExplainingHandler> handlers_;
};

}  // namespace sonora
