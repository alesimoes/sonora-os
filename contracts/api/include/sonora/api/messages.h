// SPDX-License-Identifier: GPL-3.0-or-later
//
// The messages between an interface and the engine (ADR-0007 §4.1).
//
// Two kinds of traffic, kept apart on purpose. Continuous values (meters,
// the playhead, arm state, counters) are state: a client pulls them from
// the shared state block at its own rate (state_block.h, state_view.h).
// Discrete facts (a command's result, a take that failed, the server gone,
// a model operation) are messages: they arrive in order through poll().
//
// Every message crosses the wire codec (wire.h), in process as well as
// across one, so M7 swaps the transport and nothing else.
//
// Never on the audio thread (ADR-0007 §2): these types hold std::string and
// std::vector. RT code may not even copy them.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/balance_analysis.h"
#include "sonora/api/engine_settings.h"
#include "sonora/api/meter_channel.h"
#include "sonora/api/plugin_band_layout.h"
#include "sonora/command.h"

namespace sonora::api {

// Bump on any change to a message's encoding, or a new operation kind the
// engine may send: a replica cannot apply what it cannot decode, and would
// resync for ever. A client and an engine that disagree refuse each other
// at connect, by name, with both numbers.
// 2 (M7): ModelAction::Load.
// 3 (ADR-0012 §8): PluginParameterChange, PluginCatalog,
//   EventKind::PluginFault, EngineEvent::insert,
//   ModelAction::FlushPluginState; insert operations ride ModelRequest as
//   before.
// 4 (ADR-0009 update 2026-10-14): Compound, in common/model's op codec;
//   ModelUpdate::label, the step an Undo or Redo moved over; the undo
//   window's format 3, with each step's label.
// 5 (ADR-0009 note 2026-10-18, BACKLOG Track 2 item 8): a Compound may hold
//   up to model::kMaxCompoundMembers = 256 members, not 64; a version-4
//   replica would refuse to decode the larger ones.
// 6 (BACKLOG Track 2 item 5): a track's mix carries solo_safe, in SetMix,
//   AddTrack and the undo window (format 4); a version-5 peer's decoder
//   refuses the key, and this one requires it.
// 7 (ADR-0014 M-1): MIDI in the model. New operation kinds AddMidiSource,
//   PlaceMidiRegion, EditMidi and SetMidiRouting; AddTrack carries `kind`;
//   MoveRegion, TrimRegion and SplitRegion carry `timebase`; a track's mix
//   carries its MIDI routing; the undo window's format 5.
// 8 (ADR-0015 M-1c): Load carries a session bundle, the session file with
//   the MIDI sequence files it names (session format 6); the undo window's
//   format 6, where a sequence whose file was missing at open carries its
//   reference.
// 9 (ADR-0016 §3): loop record. A new operation kind, RecordLoopTake, which
//   a version-8 peer's decoder refuses.
// 10 (ADR-0015 M-1c PR 2; 9 is loop record's): a Snapshot travels as
//   ModelUpdateKind::SnapshotHeader, SnapshotPart and Snapshot, the window's
//   chunk table in parts of at most wire::kMaxPartBytes (undo window format
//   7, sequences as spines of chunks); a Load as ModelAction::LoadPart
//   requests, slices of the same chunk table, ahead of a Load that carries
//   their index by sequence and the bare session file.
// 11 (ADR-0015 update of 2026-10-25, M-1c PR 3): ModelAction::Save; the
//   engine writes the session folder.
// 12 (ADR-0016 pre-roll and post-roll): Hello::capabilities, appended, so a
//   version-11 peer's decoder refuses this Hello and this one refuses its.
// 13 (engine.record.orphan_offer): EventKind::RecoveryOffer, which a
//   version-12 peer's decoder refuses.
// 14 (ADR-0017 Y2): PluginInfo::bridge, after has_editor, so the operator
//   sees which plugins run under Wine; a version-13 peer's decoder refuses
//   this catalog, and this one refuses its.
// 15 (ADR-0020): SetSettings carries transport.count_off_bars (session
//   format 8); a version-14 peer's op decoder refuses the key, and this one
//   requires it.
// 16 (ADR-0018 §2, §4): ModelAction::Load's `op` is wire::encode_load(),
//   the session file's path ahead of the bytes; EventKind::SessionFolder,
//   and EngineEvent::flags after `text`.
// 17 (transport.toggle_loop): SetSettings carries transport.loop_playback
//   (session format 9), refused and required as 15's bars are;
//   transport.toggle_loop takes the selection as an argument.
// 20 (ADR-0018 §3, untitled sessions; 19 was never used: the track input
//   monitor, #148, merged at 17 without a bump, and 18, held for loop
//   record, was renumbered when it landed later): Load's path may name a
//   folder with no session file, an unsaved recording, entered untitled; a
//   Load with an empty path is a new session in a fresh Untitled folder
//   when the engine has a sessions root; the first Save of an untitled
//   session renames its folder to the Save's, refused while a take is open
//   or closing. A version-17 engine refuses the folder as "no session file".
// 22 (ADR-0019, update of 2026-10-26; 21 was never used: loop record took
//   23 when it merged after this): EventKind::Latency, whose flags are a
//   LatencySource and a LatencyStatus; a version-20 peer's decoder refuses
//   the kind.
// 23 (transport.toggle_loop_record): SetSettings carries
//   transport.loop_record (session format 10), refused and required as 17's
//   loop_playback is; transport.toggle_loop_record, transport.toggle_cycle
//   (the selection as an optional argument, the range when none is set) and
//   transport.cycle_selection (the selection, required).
// 25 (ADR-0016, update "transport settings at the authority"; 24 is held
//   for the fades PR in flight): transport.punch_selection (the selection,
//   required), transport.clear_punch, transport.set_pre_roll and
//   transport.set_post_roll (frames) are engine commands, and the engine
//   refuses a punch range change, by command or SetSettings, while a take
//   is open or requested. A version-23 engine left them to the interface's
//   whole-settings SetSettings.
// 27 (ADR-0022 sends and aux buses; 26 is held for a PR in flight): the
//   operation codec has AddBus, RemoveBus, AddSend, RemoveSend, SetSendMix
//   and SetBusMix, and a Snapshot's undo window is window format 8, with aux
//   buses and sends (session format 11). A version-25 peer refuses all of
//   them.
// 28 (ADR-0023; 26 was never used, numbered while 25 was in flight, and 24
//   is still held for fades): new operation kinds RemoveTrack and
//   DuplicateTrack, which a version-27 peer's decoder refuses.
// 29 (daw.model.session_mgmt, ADR-0018 update of 2026-10-27):
//   ModelAction::SaveAs, Save As and Save Copy In, which a version-28 peer's
//   decoder refuses as an unknown action.
// 30 (ADR-0024; 29 is PR #164's): the operation codec has SetOutput, a
//   BusMix carries its solo, and a Snapshot's undo window is window format
//   9, with each track's and bus's output (session format 12). A version-28
//   peer refuses all of them.
// 31 (ADR-0026 playlists; follows 30): new operation kinds DuplicatePlaylist,
//   SetPlaylistName and RemovePlaylist, which a version-28 peer's decoder
//   refuses.
// 32 (ADR-0027; follows 31): the operation codec has EditAutomation, a
//   TrackMix carries its automation mode, and a Snapshot's undo window is
//   window format 10, with each track's automation lanes (session format
//   13). A version-31 peer refuses all of them.
// 33 (ADR-0027 §3, the write slice; follows 32): ParameterChange carries a
//   gesture (touch, move, release) and may drive ParamId::Pan; a version-32
//   peer's decoder refuses both, as left-over bytes or an unknown parameter.
// 34 (ADR-0022 update of 2026-10-31; follows 33): ParamId::SendLevel and
//   ParamId::AuxGain, and ParameterChange's `id`; a version-33 peer refuses
//   both, as an unknown parameter or left-over bytes.
// 35 (ADR-0023 update of 2026-10-31; follows 34): DuplicateTrack carries
//   `automation`; a version-34 peer's op decoder refuses the key, and this
//   one requires it.
// 36 (ADR-0027 §5, update of 2026-11-01; follows 35): an automation lane and
//   EditAutomation may be a plugin parameter's, param "plugin" with
//   "insert" and "key", and a Snapshot's undo window is window format 11
//   (session format 14). A version-35 peer refuses the param as a value it
//   does not know.
// 37 (ADR-0009 update of 2026-11-01, record-ready; follows 36):
//   transport.record_ready, and transport.play and transport.toggle_play
//   start a take while the transport is record-ready. A version-36 engine
//   has no record-ready, so its Play only plays.
// 38 (ADR-0023 update of 2026-11-02, names and colours; follows 37): new
//   operation kinds SetTrackColour, SetRegionName and SetRegionColour, a
//   region in an operation carries "colour", and a Snapshot's undo window
//   is window format 12, with each track's and region's colour (session
//   format 15). A version-37 peer refuses all of them.
// 39 (ADR-0027 §8 slice 5, Trim; follows 38): ParamId::VolumeTrim; a lane
//   in EditAutomation and the undo window may be "volume_trim", a track's
//   mix "write_trim" (window format 13, session format 16). A version-38
//   peer refuses all of them.
// 40 (ADR-0029 slice 2, plugin files in the session; follows 39): a
//   StateRef in an operation and in the undo window carries "files", the
//   plugin files an LV2 state names (window format 14, session format 17).
//   A version-39 peer refuses all of them.
// 41 (ADR-0027 §9, mute, send and strip lanes; follows 40): a lane in
//   EditAutomation and the undo window may be "mute", "send_level" or
//   "send_pan", the last two with "send"; EditAutomation's track may name an
//   aux bus or the Master (0); the undo window is window format 15, its
//   lanes one table that tracks, buses and the Master index (session format
//   18). A version-40 peer refuses all of them.
// 42 (ADR-0013 amendment of 2026-11-03, loudness; follows 41): the command
//   meters.reset, and state block layout 8 carries the meters' loudness.
//   A version-41 engine answers the command NotImplemented.
// 48 (the session-model train: ADR-0041 groups, ADR-0042 clip gain, ADR-0043
//   record modes, one bump for the three; follows 42, 43 to 47 are other
//   work's): new operation kinds SetGroup, RemoveGroup and SetRegionGain; an
//   edit state in the undo window carries "groups" and a region "gain_line";
//   SetSettings carries transport.input_only, rolls_on and quick_punch and an
//   audio track's mix track_punch (undo window format 16, session format 19);
//   the commands group.new, group.dissolve, group.toggle_suspend, clip.gain,
//   transport.toggle_input_only, transport.toggle_pre_post_roll,
//   transport.toggle_quick_punch (engine) and track.toggle_track_punch
//   (interface). A version-42 peer refuses the operations, the keys and the
//   window, and answers the commands NotImplemented.
// 51 (ADR-0048, VCA masters and folders): new operation kinds SetVca, RemoveVca,
//   SetVcaMix, SetFolder and RemoveFolder, the undo window carries "vcas",
//   "folders" and "vca_mix" (window format 17, session format 20), and the
//   commands vca.new, vca.delete, folder.new and folder.dissolve.
// 52 (the comping interface; follows 48): the interface commands comp.*
//   (swipe, copy to main, lane view), which a version-48 peer does not know.
//   Consolidate itself landed on main as 63.
// 57 (ADR-0052 clip groups, loops and sample edits, on top of 52's consolidate and comping; follows 48, 49 to 56 are
//   other work's): new operation kinds SetClipGroup and SetRegionSources; a
//   region in an operation and in the undo window carries "clip_group" and
//   "loop" (window format 20, session format 24); the commands clip.group,
//   clip.ungroup, clip.loop, clip.unloop and sample.* (interface) and
//   sample.edit (engine). A version-48 peer refuses the operations and the
//   keys, and answers sample.edit NotImplemented.
// 59 (ADR-0009 update of 2026-11-04, Shuffle): the operation kind ShiftRegions, the
//   ripple Shuffle's Clear, Cut, Paste, Duplicate and Repeat end with. A
//   version-42 peer's op decoder refuses the kind.
// 49 (ui.mixer.bounce; follows 48, the highest any open PR reserved when
//   this was cut): the commands mix.bounce and mix.bounce_cancel, the
//   capability "mix.bounce", and EventKind::Bounce, which a version-42
//   decoder refuses as an unknown kind. 43 to 48 are other PRs' and are not
//   in this tree.
// 56 (plugins.graph.freeze, plugins.offline; ADR-0051): the commands
//   track.freeze, track.commit, track.process_selection, track.unfreeze and
//   track.render_cancel, the capability "track.render", EventKind::Render
//   (10; a version-49 decoder refuses it as an unknown kind), and the
//   optional "freeze" key of an AddPlaylist operation and of a playlist in
//   the undo window, which a version-49 decoder refuses as an unknown key.
// 61 (interchange.audio.export; 50 to 60 are other PRs'): mix.bounce takes
//   the words file=, rate= and dither= and format=int16. A version-49 engine
//   would refuse them one by one; the bump makes it refuse the connection
//   instead of writing a 24-bit BWF for a request that asked for a FLAC.
// 62 (daw.model.session_mgmt, ADR-0030 amendment; follows 61, the highest taken in
//   this bundle): a Load whose file starts with kLoadTemplatePrefix opens
//   a template as a new session in a fresh Untitled folder, never in the
//   template's own. A version-42 engine refuses the path as not absolute.
// 63 (ADR-0031 §6, session.consolidate; main reserved 43 before this bundle
//   merged, renumbered after 62): the commands session.consolidate and
//   session.consolidate_cancel, and EventKind::Consolidate (9), which an
//   older decoder refuses as an unknown kind.
// 65 (ADR-0057, plugin telemetry and descriptor hints): PluginParam carries
//   `section`, `widget` and `curve_source`, PluginInfo carries `meters` and
//   `curves`, and PluginTelemetry (wire type 10) streams an insert's meters
//   and curves at no more than kTelemetryMaxHz. A peer of another version is
//   refused at Hello, as for every bump, so no half-understood catalog is read.
// 66 (editing-ui bundle): the changes numbered 61 to 63 above landed together
//   on top of 65; a peer of 65 or lower is refused at Hello.
// 67 (session-model bundle union; 48, 51, 52, 57 and 59 above were numbered on
//   its branch, renumbered after main took 66): ShiftRegions, Shuffle ripple,
//   groups, clip gain, record modes, VCAs, folders, clip groups and loops.
// 68 (ADR-0060, hardware output paths): Hello carries `input_count` and
//   `output_count`, the device channels the engine opened, and the operation
//   codec has SetBusPath; the undo window's aux bus carries `hardware`
//   (65535: none). A peer of 67 or lower is refused at Hello.
// 69 (ADR-0058, side-chain keys; the daemon reserved none, so the next free
//   number on main): the operation codec has SetInsertKey, the undo window's
//   insert carries `key_bus` (window format 21), and PluginInfo carries
//   `key_inputs`. A peer of 68 or lower is refused at Hello, so an older
//   engine never meets the command.
// 71 (ADR-0204, Preferences engine settings; reserved by the daemon, 70 being
//   another PR's): EngineSettingsSet (wire type 11) and EngineSettingsReport
//   (wire type 12) carry the autosave interval, the backup count, the
//   AutoMatch time, the audio device and the buffer (engine_settings.h). A
//   peer of 70 or lower is refused at Hello, so an older engine never meets
//   a type byte it would refuse as unknown.
// 73 (ADR-0088 amendment of 2026-11-15, plug-in editors; the coordinator
//   reserved it): the commands plugin.editor.open and plugin.editor.close
//   are implemented, with the slot alone as their argument, the capability
//   "plugin.editor", and EventKind::PluginEditor (11), which an older
//   decoder refuses as an unknown kind (api/plugin_editor.h). A peer of 72
//   or lower is refused at Hello.
// 74 (ADR-0244, reserved by the coordinator):
//   an aux bus and the Master carry insert chains. The undo window's aux bus
//   carries `inserts`, its edit state `master_inserts` (window format 22);
//   AddInsert and MoveInsert may name an aux bus, or the Master as 0. The
//   state block is layout 10. A peer of 73 or lower is refused at Hello.
// 75 (ADR-0245, Record Safe; reserved by the coordinator, 72 being another
//   PR's): an audio track's mix carries `record_safe` in SetMix, AddTrack and
//   the undo window (window format 23, session format 28), and the interface
//   command track.toggle_record_safe flips it. The engine refuses
//   track.toggle_arm on a safe track and track.arm_all passes it by. A peer
//   of 74 or lower refuses the key, so it is refused at Hello.
// 76 (ADR-0204 amendment of 2026-11-15, the default record folder; the
//   coordinator reserved it, 74 being #817's and 75 #824's): EngineSettings
//   carries `record_folder` after the buffer, SettingsRefusal has
//   RecordFolder (7) and the report's pending flags
//   kSettingsPendingRecordFolder, which an older decoder refuses as
//   unknown. A peer of 75 or lower is refused at Hello, so neither side
//   meets a settings message of the other length.
// 77 (ADR-0247, the session key; session format 29, window format 24):
//   SetSettings and the Snapshot's settings may carry "key" ("A minor"),
//   which a decoder of 76 or lower refuses as unknown; the interface command
//   session.key sets it and every AS Tuner's Key and Scale. A peer of 76
//   or lower is refused at Hello.
// 78 (ADR-0248, the audio device chosen from the interface; the coordinator
//   reserved it): the commands audio.device.list and audio.device.select,
//   the capability "audio.device" and EventKind::AudioDevices (12), which an
//   older decoder refuses as an unknown kind (api/audio_device.h). A peer of
//   77 or lower is refused at Hello.
// 88 (ADR-0260, the loop preview; the coordinator reserved it, 79..87 are
//   other PRs'): the commands loop.preview.start and loop.preview.stop, the
//   capability "loop.preview" and EventKind::LoopPreviewEnded (13), which an
//   older decoder refuses as an unknown kind (api/loop_preview.h). A peer of
//   another version is refused at Hello.
// 92 (ADR-0270, the engine switched to a session's sample rate; the
//   coordinator reserved it, 89..91 are other PRs'): the command
//   engine.rate.switch and the capability "engine.rate"
//   (api/engine_rate.h). A peer of another version is refused at Hello.
// 94 (ADR-0263, the bounce source and MP3; reserved at the merge with 92
//   on main, 93 is #887's; first reserved as 90): mix.bounce takes source=main|output:<ids>|
//   tracks:<ids>, each=1, file=mp3 and vbr=0|2, and the capability
//   "mix.bounce.source" says the engine renders a source (api/bounce_source.h).
//   A peer of 93 or lower is refused at Hello.
// 95 (ADR-0272, plugin response graphs; the coordinator reserved it, 93 and
//   94 being other PRs'): PluginTelemetry carries, after its curves, the
//   pre and post spectrum (0 or kSpectrumBins dB values each), the
//   gain-reduction history (at most kGrHistoryPoints) and the graph's
//   nodes (at most kMaxGraphNodes), which an older decoder refuses as
//   bytes left over; the commands plugin.graph.watch and
//   plugin.graph.unwatch and the capability "plugin.graphs"
//   (api/plugin_graphs.h). A peer of another version is refused at Hello.
// 96 (ADR-0273, direct hardware outputs; first reserved as 91, renumbered to
//   93, then to 96 when 95 landed first): the operation codec's SetBusPath carries `width`
//   and the codec has RouteToHardware; the undo window's aux bus carries
//   `hardware_width` and `implicit` (window format 25, session format 30).
//   Hello carries `output_names`, one per output, and the AudioDevices
//   event's state line carries the running device's output names after its
//   six fields, so a device change re-announces them. A peer of another
//   version is refused at Hello.
// 97 (ADR-0124 amendment of 2026-11-15, LTC sync; renumbered from 79, main took 88, 92, 94, 95 and 96 since): the command sync.ltc.set and
//   EventKind::LtcSync (14), which an older decoder refuses as an unknown
//   kind (api/ltc_sync.h). A peer of 96 or lower is refused at Hello.
// 98 (ADR-0279, Combine to Stereo / Split to Mono): the commands
//   track.combine_stereo (one or two track ids) and track.split_mono (one
//   id), and the capability "track.stereo_combine". No codec, window or
//   session format change. A peer of 97 or lower is refused at Hello.
// 99 (ADR-0287, overlapping groups): a SetGroup may name a track that is in
//   another group, and a move reaches the members of every group linking it.
//   The encoding does not change, but a peer of 98 or lower would refuse such
//   a SetGroup mid-session or expand a move to one group only, so it is
//   refused at Hello.
// 100 (ADR-0288, Consolidate on several tracks):
//   session.consolidate takes "tracks=<id>[:<playlist>],..." (api/
//   consolidate_argument.h) under the capability "session.consolidate_batch".
//   An engine without it refuses tracks= whole with
//   kConsolidateOneTrackRefusal. The Consolidate event keeps its layout:
//   `frame` is the overall fraction, `insert` the track being rendered (the
//   first for Done), Failed/Cancelled text names the track. No codec,
//   window or session format change. A peer of 99 or lower is refused at Hello.
// 101 (ADR-0289, two or more audio interfaces; reserved by the coordinator): the commands devices.list, devices.set_master and
//   devices.measure_latency, EventKind::DeviceSet (15), which an older
//   decoder refuses as an unknown kind, and the capability
//   "audio.device_set" (api/device_set.h); state layout 11's
//   InterfaceState; the operation codec's TrackMix carries "input_unit"
//   (window format 26, session format 32). A peer of another version is
//   refused at Hello.
// 102 (ADR-0289 amendment of 2026-11-18): the DeviceSet event's text may end
//   with an empty line then "unassigned" lines (tracks whose interface is
//   missing, by unit) and "lost" lines (an interface gone and the frame),
//   api/device_set.h. A 101 engine never writes them; with both lists empty
//   the text is 101's byte for byte. Runtime only: no state layout, session
//   or window format change. A peer of another version is refused at Hello.
// 104 (ADR-0301, missing media; reserved by the coordinator, 103 is another
//   branch's): EventKind::MissingMedia (16), which an older decoder refuses
//   as an unknown kind (api/missing_media.h), and the operation
//   RelinkSource, which an older op codec refuses as an unknown kind. No
//   state layout, session or window format change. A peer of another
//   version is refused at Hello.
// 105 (ADR-0303, restore from autosave; reserved by the coordinator): a
//   Load whose path starts with kLoadRestoreAutosavePrefix opens the saved
//   file with restore (api/autosave_restore.h); CommandReply carries
//   `restored_from_autosave_at`; ModelAction::DiscardAutosave (9), which an
//   older decoder refuses by range; EngineSettings carries `autosave_keep`
//   and SettingsRefusal::AutosaveKeep (8). A Load without the prefix is
//   104's byte for byte. No state layout, session or window format change.
//   A peer of another version is refused at Hello.
// 106 (ADR-0307, the Mix Assistant; reserved by the coordinator): the
//   commands mix.plan.propose, mix.features and mix.plan.apply beside the
//   capability mix.assist (api/mix_assist.h); their Ok reply carries the
//   plan or the feature bundle in CommandReply::message. No message layout,
//   state layout, session or window format change. A peer of another
//   version is refused at Hello.
// 107 (ADR-0308, the banded panel layout hint; reserved by the
//   coordinator): every PluginCatalog entry ends with PluginInfo::layout
//   (api/plugin_band_layout.h), so a 106 catalog decoder runs short and a
//   107 one reads past a 106 entry. No state layout, session or window
//   format change. A peer of another version is refused at Hello.
// 108 (ADR-0298, meter channel layout; reserved by the coordinator, 103 was
//   taken): every PluginMeterInfo carries `channel` (api/meter_channel.h)
//   after `max`, so a 107 catalog decoder misreads a 108 entry. The decoder
//   refuses an undefined channel and a left meter without its right. No
//   state layout, session or window format change. A peer of another
//   version is refused at Hello.
// 109 (ADR-0306, the bounce result and its dropouts; reserved by the
//   coordinator): BounceState gains FinishedWithDropouts (4), which a 108
//   decoder refuses by range; the Bounce event's text may carry a second
//   line of report words (api/bounce_report.h); mix.bounce reads
//   stop_on_dropout=1; capability mix.bounce.dropouts. No message layout,
//   state layout, session or window format change. A peer of another
//   version is refused at Hello.
// 110 (ADR-0337, the agent session; reserved by the coordinator): commands
//   agent.begin/read/apply/diff/measure/note/commit/rollback and the
//   operator's agent.approve/reject (Review mode) beside the
//   capability agent.control (api/agent_control.h, limits in
//   api/agent_policy.h, ADR-0338), and EventKind::AgentAudit (17) and
//   AgentState (18), which a 109 decoder refuses by range. No message
//   layout, state layout, session or window format change. A peer of
//   another version is refused at Hello.
// 111 (ADR-0341, full coverage and policy profiles; reserved by the
//   coordinator): command agent.command (AgentCommand and its reply),
//   AgentBegin's optional `profile` line (careful, the default and not
//   written, or full) and AgentVerdict::Ran (5), which a 110 decoder
//   refuses by range. A peer of 110 is refused at Hello, so it is never
//   sent agent.command or profile full. No message layout, state layout,
//   session or window format change.
// 112 (ADR-0343, the About window; reserved by the coordinator): command
//   about.get beside the capability "about", whose Ok reply's message is
//   encode_about_info() (api/about.h): version, build id, commit date,
//   channel, protocol, licence. No message layout, state layout, session or
//   window format change. A peer of another version is refused at Hello.
// 113 (ADR-0345, the Tonal Trim editor; reserved by the coordinator):
//   commands plugin.file.set and plugin.file.get beside the capability
//   "plugin.files" (api/plugin_files.h), and PluginLayoutKind::BandTrim
//   with PluginBandLayout::trim appended to a catalog entry's layout
//   (api/plugin_trim_layout.h). A peer of another version is refused at
//   Hello. No state layout, session or window format change.
// 114 (ADR-0347, Mix Assistant notes and A/B; reserved by the coordinator,
//   112 and 113 being taken): MixPlanStep's "note" lines, which a 111
//   decoder refuses as an unknown tag, and command mix.plan.ab beside the
//   capability mix.ab_match (api/mix_plan_ab.h). No message layout, state
//   layout, session or window format change. A peer of another version is
//   refused at Hello.
// 115 (ADR-0348, amends ADR-0341; next free, for the coordinator to confirm):
//   AgentCommand's optional `target` line (a track index for a
//   CommandTarget::Track id; absent means none), which a 111 decoder
//   refuses as an unknown key. kAgentDestructiveOps (PlaceRegion,
//   MoveRegion, TrimRegion: the commit of a job that staged one waits for
//   the operator in every mode) and session.import_audio destructive and
//   mapped from the ssp tool session.import change the engine's answers,
//   not a layout. No message, state, session or window format change.
// 116 (ADR-0349, reference styles on the wire; 112 to 115 are taken): command mix.refx.register (api/refx_style.h), beside
//   mix.plan.propose under mix.assist. Its argument is a tag and seven
//   numbers; no report, audio or path. A peer of another version is refused
//   at Hello, so a 111 engine is never sent it. No message layout, state
//   layout, session or window format change.
// 117 (ADR-0352, four published curves): wire::kMaxPluginCurves goes from 2
//   to 4, with the telemetry region's kMaxTelemetryCurves (layout version 3).
//   A 116 decoder refuses a PluginInfo or a PluginTelemetry with a third
//   curve, hence the bump; a peer of another version is refused at Hello.
//   No message layout, state layout, session or window format change.
// 118 (ADR-0353, Sync Tracks): operation SetPlaylistRegions
//   (model/playlist_regions.h), which replaces an audio playlist's regions
//   and crossfades as a whole, at most kMaxPlaylistRegions of each. A 117
//   decoder refuses it as an unknown op; a peer of another version is
//   refused at Hello. No message layout, state layout, session or window
//   format change.
// 119 (ADR-0355, the click strip): SetSettings may carry "click" (its
//   fader, mute and hardware route; model/click_bus.h), and the commands
//   click.set_level, click.toggle_mute and click.set_output. A 118 decoder
//   refuses the key as unknown; a peer of another version is refused at
//   Hello. No message layout or state layout change; session format 33.
// 120 (ADR-0354, loudness monitor): commands loudness.monitor.source and
//   loudness.monitor.reset (api/loudness_monitor.h), and state layout 14,
//   the monitor tap's readings and scope ring (api/state_monitor.h). A peer
//   of another version is refused at Hello.
// 121 (ADR-0358, remove unused audio): commands session.unused.scan,
//   session.unused.remove, session.trash.list, session.trash.restore and
//   session.trash.purge under the capability session.unused_media
//   (api/unused_media.h). A peer of another version is refused at Hello.
//   No message layout, state layout, session or window format change.
// 122 (ADR-0367, inserts that widen a mono track): PluginInfo::widen, after
//   the layout, and state layout 15, TrackFlag kTrackStereoOut. A peer of
//   another version is refused at Hello. No session or window format change.
// 123 (ADR-0371, strip filters): a track mix carries `filters`, its
//   high-pass and low-pass (api/track_filters.h), in SetMix, AddTrack and the
//   undo window when not the default (window format 28, session format 35),
//   and the interface commands track.hpf.toggle and track.lpf.toggle flip
//   them. A peer of 122 or lower refuses the key, so it is refused at Hello.
// 124 (ADR-0373, volume automation relative to the fader): a Volume
//   lane's points are an offset in dB on the strip's fader
//   (model::kMinOffsetDb .. kMaxOffsetDb), no longer an absolute level, and
//   no lane or EditAutomation is volume_trim. ParamId::VolumeTrim stays in
//   the enum and is refused: a ride sends Gain in every mode, and in Touch,
//   Latch, Write and the Trim modes the engine writes the fader's movement
//   as an offset. Session format 36. A peer of another version is refused
//   at Hello, so an older interface never draws offsets as levels.
// 125 (ADR-0380, live agent with full parity): agent.begin requests Full
//   unless it says `profile careful`; a commit reply lists the job's removing
//   members (`removed`); kAgentHeldFileActs are the agent acts held for the
//   operator. A peer of another version is refused at Hello, so no begin
//   crosses the change of default.
// 126 (ADR-0380 U2, parity with the interface command surface): the engine
//   relays the agent's view, window, tool and selection commands to the
//   interface as EventKind::InterfaceCommand (api/agent_ui_relay.h); the
//   agent's document commands are staged in its job. A peer of 125 or lower
//   would drop the event as unknown, so it is refused at Hello.
// 127 (ADR-0027 §10, strip automation modes): BusMix and MonitorBus carry
//   `automation` when it is not read, in SetBusMix, AddBus, SetMonitorBus
//   and the undo window (window format 29), session format 37; a trim mode
//   on either is refused. An AuxGain ParameterChange's Touch and Release
//   hold an aux return off its lanes in Touch, Latch and Write as a track's
//   do. The plan plays a bus's Volume, Pan and Mute lanes, the Master's
//   Volume, a send's level and pan and a track's Mute. A peer of another
//   version is refused at Hello, so an older interface never drops a mode.
// 128 (ADR-0356 section 15, plan finisher.role_rack C1): finisher.status
//   answers the AS Track Finisher's status block as text and finisher.learn
//   runs Learn as one atomic parameter write (api/finisher_control.h). A peer of 127
//   would not read the status reply, so it is refused at Hello.
// 129 (plan engine.bounce_realtime_lead, B1): latency.report reads the
//   playing plan's delay compensation, its shortfall, the Master's latency
//   and every insert's latency per strip (api/latency_report.h). A peer of
//   128 does not know the read, so it is refused at Hello.
// 131 (bus groups and colours): operation SetBusColour, a bus's "colour" in
//   the undo window (window format 30), bus ids among a SetGroup's members,
//   session format 38. 130 was never used.
// 132 (ADR-0387, console strip): a track mix carries "input_stage" (trim and
//   phase) when it is not the default (session format 39, window format 31);
//   the interface commands track.trim, track.polarity.toggle, track.hpf.set,
//   track.lpf.set and view.clip_gain_line.
// 133 (ADR-0394): monitor.toggle_mute, monitor.toggle_mono and
//   monitor.toggle_low_latency, with their
//   TransportFlags (state layout 16). First met under this number too, as no
//   build of 130 to 132 was released: EventKind::AudioOutput (ADR-0248), the
//   bounce report's measures (ADR-0306 item 7) and pitch.tune's notes in time
//   (ADR-0398).
// 134 (ADR-0418): operation SetMarkerRange, a marker's start and length in
//   one step, which an older op codec refuses as an unknown kind.
// 135 (ADR-0419, AS Loudness' Reference view): commands balance.analysis.set
//   and balance.analysis.reset, and BalanceSpectra (wire type 13,
//   api/balance_analysis.h), which an older client would refuse as an unknown
//   message. A peer of another version is refused at Hello. No state layout,
//   session or window format change.
// 136 (ADR-0396 section 7): wire::kMaxPluginMeters goes from 8 to 16, with the
//   telemetry region's kMaxTelemetryMeters (layout version 4). A 134 decoder
//   refuses a PluginInfo or a PluginTelemetry with a ninth meter. No message
//   layout, state layout, session or window format change. 135 is ADR-0419's.
constexpr uint32_t kProtocolVersion = 136;

// ADR-0279: an interface offers Combine to Stereo and Split to Mono only to
// an engine announcing this.
inline constexpr const char* kCommandCombineStereo = "track.combine_stereo";
inline constexpr const char* kCommandSplitMono = "track.split_mono";
inline constexpr const char* kCapabilityStereoCombine = "track.stereo_combine";

// ModelAction::Load's file, when it starts with this and names a template's
// session file: the engine makes a new Untitled folder in its sessions
// folder, copies the template's "Plugin State" and "Plugin Files" into it,
// and enters that folder with the document the Load carries. The template's
// folder is only read, so a take, an autosave or a failed Save As cannot
// write into it (ADR-0030 section 3). A path never starts with '@'.
inline constexpr const char* kLoadTemplatePrefix = "@template:";

// Hello::capabilities: transport.play and transport.toggle_play take an
// "A-B" frame range as their argument and play it with pre- and post-roll.
// An engine without it ignores the argument and plays from the playhead with
// no end, so an interface sends the range only to an engine announcing this.
inline constexpr const char* kCapabilityPlayRange = "transport.play.range";

// --- client -> engine -------------------------------------------------------

// A named, key-mappable, discrete command. `seq` is assigned by
// EngineControl::send(), which returns it; whatever the caller put there is
// overwritten.
struct CommandRequest {
    uint64_t seq = 0;
    std::string command;   // an id from command_catalog(), Engine domain
    int32_t target = -1;   // track index; negative means none given
    std::string argument;
};

// Continuous values: fader drags, surface faders. Append-only enum.
enum class ParamId : uint32_t {
    Gain = 0,   // linear, 0 .. 4 (+12 dB)
    Pan = 1,    // -1 (left) .. +1 (right)
    // ADR-0022 update of 2026-10-31: addressed by ParameterChange::id, not
    // by track. Linear, 0 .. 4, as Gain.
    SendLevel = 2,
    AuxGain = 3,
    // Refused since protocol 124 (ADR-0373): the trim fader is the volume
    // fader, whose movement Trim adds to the Volume lane. Kept so the enum
    // stays append-only.
    VolumeTrim = 4,
};

// What an engine of protocol 124 or later answers a ParamId::VolumeTrim.
inline constexpr const char* kVolumeTrimRefusal =
    "the trim fader is the volume fader since protocol 124 (ADR-0373): send Gain";

// Where a change sits in the operator's gesture (ADR-0027 §3). In Touch,
// Latch and Write a parameter plays its live value instead of its lane from
// Touch on, and in Touch returns to the lane from Release. Move is every
// step between, and all a surface without touch sensing sends.
enum class Gesture : uint32_t { Move = 0, Touch = 1, Release = 2 };

struct ParameterChange {
    uint64_t seq = 0;
    uint32_t track = 0;
    ParamId param = ParamId::Gain;
    float value = 0.0f;
    Gesture gesture = Gesture::Move;
    // The send's model id for SendLevel, the aux bus's for AuxGain; `track`
    // is ignored for them. An id, because a track's send changes strip
    // index when the tracks are reordered.
    uint64_t id = 0;
};

// A value moved in the plugin's own editor (ADR-0012 §8) comes from the
// host, not from a client, so no client sends its SetInsertParams. The
// engine records it itself: at the end of each ParamTouched gesture, and
// on EditorClosed for whatever moved without a gesture end (an LV2 UI that
// never says one), it applies SetInsertParams with the insert's whole
// value list, the moved keys set, and every replica gets it as a
// ModelUpdate like any other. So the generic panel, compare and the saved
// values follow the editor, at most one gesture behind. Nothing is sent
// while a gesture runs.
//
// A plugin parameter moving: a knob drag or a surface encoder (ADR-0012 §8).
// ParameterChange stays track-only. The engine maps it to the insert's
// chain and hands it to the audio thread; the end of the gesture is saved
// with the model's SetInsertParams, as a fader's is with SetMix.
//
// Addressed by insert id and stable key, never by the catalog's dense
// index: a rescan may reorder a plugin's parameters while a drag is in
// flight, and an index from the old catalog would then move another
// parameter. The engine resolves the key against the running instance's
// own table, built by the scan that instantiated it, so the change reaches
// the parameter the operator touched or is refused. Protocol version 3.
struct PluginParameterChange {
    uint64_t seq = 0;
    uint64_t insert = 0;   // the insert's model id
    // PluginParam::key: the LV2 port symbol or the VST3 ParamID in decimal,
    // as the session file stores it (ADR-0012 §6.1).
    std::string key;
    // Format-native (ADR-0012 §5.2): the LV2 port value, or the VST3
    // normalised value. The engine refuses one outside the parameter's range.
    float value = 0.0f;
};

// The model path (ADR-0009 §2). The engine owns the document; a client
// submits a fully resolved operation and learns the outcome twice: a
// CommandReply for its own request, and a ModelUpdate that every replica
// receives, its own included. A client never applies its own operation.
// Append-only enum.
enum class ModelAction : uint32_t {
    Apply = 0,   // `op` is one operation, encoded by common/model's op codec
    Undo = 1,
    Redo = 2,
    Resync = 3,  // send me the whole document; I lost track of the revisions
    // Open another session: `op` is a session bundle, the session file with
    // the MIDI sequence files it names, or a bare session file (common/
    // model's session_file.h, decode_session_bundle). The engine's document
    // becomes it, with a new undo history, and every replica gets a
    // Snapshot. Bytes rather than a path, so the engine needs no view of the
    // interface's filesystem and File > Open's checks stay where the dialog
    // is. Protocol version 2; a bundle since 8; since 10, or after LoadPart
    // requests, an index of the parts' chunks by sequence and the bare
    // session file (common/model's encode_load_parts). Refused, the session
    // kept, when the new document's Snapshot could not be sent.
    //
    // Since 16 `op` is wire::encode_load(): the session file's absolute path
    // in the engine's filesystem (the control socket is local, as for Save),
    // then those bytes. The engine reads the session from the bytes, not
    // the file; the path says which folder the session owns (ADR-0018 §2).
    // It checks that the path is a regular file and enters its session
    // folder, "Session File Backups/" resolving to the folder above, before
    // the document swaps: lock, recovery, medium. A refusal there keeps the
    // old session, its document and its folder. Refused while a take is
    // open or closing: the take belongs to the session it was started in.
    // Since 20 (ADR-0018 §3) the path may name a folder holding no session
    // file, an unsaved recording, which is entered untitled; one holding a
    // session file is refused, naming it. An empty path is a new session:
    // a fresh Untitled folder under the engine's sessions root (the active
    // one if it is untitled and holds nothing), or, with no root (--dir
    // runs, tests), the active folder. And a Save of an untitled session
    // into a folder that does not exist, beside it on its filesystem,
    // renames its folder there first, refused during a take.
    Load = 4,
    // Bring the document's plugin values up to date with the running
    // plugins (ADR-0012 §8): before File > Save, and before an insert is
    // copied or compared. `op` is empty for every insert, or one insert's id
    // in decimal. The engine has each running plugin's state written to its
    // file and applies SetInsertState, and SetInsertParams for values moved
    // in the plugin's own editor and not yet recorded; every replica gets
    // those as ModelUpdates, and the reply comes after the last of them, so
    // once it is Ok the replica holds what a session file must. Failed names
    // each insert whose state could not be had (its host down, GetState
    // timed out); the others' updates still went out. An insert that is not
    // running already has its last state in the document. Protocol 3.
    FlushPluginState = 5,
    // One part of a Load in parts (ADR-0015 §4, protocol 10): a slice of the
    // session's MIDI chunk table in the Snapshot's own part form, whole
    // chunks, at most wire::kMaxPartBytes (common/model's encode_load_parts),
    // so a sequence of any size crosses. The engine decodes and checks each
    // part as it arrives, and replies to each; the Load that follows says
    // which chunks make each sequence. A refused part abandons the Load:
    // the parts before it are dropped and the Load is refused with its
    // reason. The parts are this client's alone until its next Load.
    LoadPart = 6,
    // File > Save (ADR-0015 update of 2026-10-25, protocol 11): `op` is
    // wire::encode_save(), the session file's absolute path in the engine's
    // filesystem (the control socket is local) and the canonical bytes the
    // client serialised from the document it shows. The engine's saver
    // thread writes each MIDI sequence file those bytes name, from the
    // engine's own document, then the session file, atomically, and deletes
    // sequence files no kept session file names. The reply comes when the
    // save is done: Ok with an empty message when it is durable, Ok with a
    // caution when the file was written but not made durable, Failed with
    // the reason, the previous file as it was, otherwise. A sequence the
    // bytes name that the engine's document does not hold (an edit it
    // refused) fails the save. While a take is open the save waits for the
    // disk thread's next checkpoint, and every client is told so.
    //
    // Since 29 each save keeps the bytes it replaced as a rotated backup in
    // "Session File Backups/", the newest 20 by default, and the engine
    // autosaves its own document beside them (session-format.md, "Saving"
    // step 5, "Autosave"); neither changes this request.
    Save = 7,
    // File > Save As and File > Save Copy In (protocol 29; ADR-0018 §5 and
    // its update of 2026-10-27): `op` is wire::encode_save_as(), the new
    // session file's absolute path, the kSaveAs* flags and the bytes, as for
    // Save. The engine makes the file's folder, which must not exist or be
    // empty, a self-contained session: every file of the active folder's
    // "Audio Files/" and "MIDI Files/" linked or copied there, the plugin
    // states and sequence files the bytes name, and the session file last.
    // The active folder is only read. Then, unless kSaveAsCopy, the engine
    // enters the new folder, announcing it in a SessionFolder event before
    // the reply: takes from then on go there. Ok with a caution when the
    // copy is written but the session could not move (the reply says why and
    // the SessionFolder event still names the old folder). Refused while a
    // take is open, closing or about to start, for a folder inside the
    // active one or holding it, and for kSaveAsNoAudio without kSaveAsCopy:
    // a session the operator goes on with never points outside its folder.
    SaveAs = 8,
    // "Revert to saved" after a restore from autosave (ADR-0303, protocol
    // 105): `op` is empty. The engine loads its session file again, without
    // the autosave, and sets the autosave aside under the rotated name of
    // session-format.md "Autosave" (never deleted); every replica gets a
    // Snapshot, as for Load. Refused when the session has no saved file or
    // while a take is open or closing.
    DiscardAutosave = 9,
};

// ModelAction::SaveAs's flags.
// Save Copy In: the session stays in its folder; the copy is left as made.
inline constexpr uint32_t kSaveAsCopy = 1u << 0;
// Save Copy In without "All audio files": the session file, plugin states
// and sequence files only; the copy's audio is offline until it is copied
// in by hand. Only with kSaveAsCopy.
inline constexpr uint32_t kSaveAsNoAudio = 1u << 1;
inline constexpr uint32_t kSaveAsFlags = kSaveAsCopy | kSaveAsNoAudio;

struct ModelRequest {
    uint64_t seq = 0;
    ModelAction action = ModelAction::Apply;
    // Opaque here: contracts/api may not depend on common/model (ADR-0007
    // §1), so the operation crosses as bytes and common/model decodes them.
    std::string op;
};

// --- engine -> client -------------------------------------------------------

// First message after connect. A version mismatch is refused, loudly.
struct Hello {
    uint32_t protocol_version = 0;
    uint32_t state_layout_version = 0;
    uint32_t sample_rate = 0;
    uint32_t buffer_frames = 0;   // 0 until the backend's first period
    uint32_t track_count = 0;
    std::vector<std::string> track_names;   // track_count entries
    // Engine-domain commands with a handler. Together with the client's own
    // registry this is ensure_essentials()'s `implemented` (ADR-0007 §5).
    std::vector<std::string> implemented_commands;
    // What the engine does beyond the command ids, named by the kCapability
    // constants above; an id this build does not know is ignored.
    std::vector<std::string> capabilities;
    // The device channels the engine opened, in and out (ADR-0060): what I/O
    // Setup lists and an output path may name. 0: the engine did not say.
    uint32_t input_count = 0;
    uint32_t output_count = 0;
    // The device's name for each output, `output_count` entries (ADR-0273):
    // the backend's port name, or empty where it gives none, which an
    // interface shows as "Out N" counted from 1.
    std::vector<std::string> output_names;
};

// The answer to one CommandRequest, ParameterChange or ModelRequest.
struct CommandReply {
    uint64_t seq = 0;
    DispatchResult result = DispatchResult::Ok;
    std::string message;   // the reason when result is not Ok; may be empty
    // A Load with restore (ADR-0303, protocol 105) that opened the autosave:
    // when that autosave was written, Unix milliseconds. 0 for every other
    // reply, and for a restore Load that opened the file.
    uint64_t restored_from_autosave_at = 0;
};

// Append-only enum.
enum class EventKind : uint32_t {
    // A line the interface keeps on screen for the session ("recording from
    // onboard audio: no USB interface found").
    Notice = 0,
    // Why no input is connected; empty text means they are connected again.
    // The interface shows the latest one until it is cleared.
    InputsMissing = 1,
    // The open take stopped writing (full disk, 4 GB limit); `track` is -1
    // and `frame` the take number. Empty text clears it: the next take
    // records cleanly.
    TakeFailed = 2,
    // The backend stopped calling the engine (server gone, rate or quantum
    // change, device gone). The engine closes the take; the interface says
    // why and leaves.
    Fatal = 3,
    // An insert is down: its host crashed, was removed for missed blocks,
    // is restarting, refused the plugin, produced non-finite samples; the
    // plugin is missing; or plugins cannot be hosted at all (ADR-0012 §8).
    // `insert` is the insert's model id, which a MoveInsert or a
    // ReorderTracks in flight does not change; `track` is -1, and the
    // interface finds the slot in its replica. The text names the plugin,
    // its track and its slot, for a log. One fault stands per insert, the
    // latest replacing the one before; empty text clears it (the insert
    // runs again, or is gone: removed, undone, inactive, another session
    // opened). A client that attaches later is sent every fault that still
    // stands, and no other. Protocol 3.
    PluginFault = 4,
    // Takes on disk the open session does not name: one an engine died
    // recording, or one closed after the last save (session-format.md,
    // "Crash recovery"). `text` says where each would go, one line per
    // take; `frame` is how many there are. The interface offers them, and
    // nothing is placed until it sends session.place_recovered (or
    // session.leave_recovered leaves them in Audio Files and records them
    // in the document's settings.left_takes, so they are not offered
    // again). Only takes of the open session are offered: by the session
    // id in their Description. One offer stands at a time, replaced at
    // every session open; empty text withdraws it. A client that attaches
    // later is sent the one that stands. Protocol 13.
    RecoveryOffer = 5,
    // Where the open session lives (ADR-0018 §4): `text` is the active
    // session folder's absolute path in the engine's filesystem, `flags`
    // kFolderUntitled and kFolderReadOnly, `frame` the medium's free bytes
    // when the folder was entered (0: not known). Its takes, wrap lists and
    // plugin states are written there, so a Save of this session belongs
    // there too. One stands from the engine's start, replaced at every
    // folder change; a client that attaches later is sent it. Protocol 16.
    SessionFolder = 6,
    // The round trip L takes are compensated by, and the loopback probe
    // (ADR-0019, update of 2026-10-26): `frame` is L in frames, `flags`
    // latency_flags(), its source and the probe's status, `insert` how many
    // outputs the probe may play on, `text` the probe's own words with its
    // figures (empty before any measurement). One stands from the engine's
    // start, replaced at every change and at every ping while measuring; a
    // client that attaches later is sent it. Protocol 22.
    Latency = 7,
    // A Bounce Mix render (api/bounce.h, protocol 49): `frame` the fraction
    // rendered in thousandths, `insert` the frames in the file once Done,
    // `flags` a BounceState, `text` the file's relative path once Done or why
    // it Failed or was Cancelled. One stands from the first progress, held
    // after the last until the next bounce, so a failure stays on screen
    // until dismissed and a client that attaches later is sent it.
    Bounce = 8,
    // A consolidate render (ADR-0031 §6, protocol 63): `insert` is the
    // track's model id, `flags` a kConsolidate* state, `frame` the fraction
    // rendered in thousandths while Running, `text` why it Failed or what
    // finished it. One stands from the first request, replaced at every
    // step and held after the last one until the next request, so a failure
    // stays on screen until the operator dismisses it and a client that
    // attaches later is sent it. For a tracks= batch (protocol 100,
    // ADR-0288) `frame` is the overall fraction, `insert` the track being
    // rendered (the first for Done) and Failed/Cancelled text names it.
    Consolidate = 9,
    // A render in place (api/render.h, protocol 56): `frame` the fraction in
    // thousandths, `insert` the track's model id, `flags` a RenderState,
    // `text` what was done once Done or why it Failed or was Cancelled. One
    // stands from the first progress, held until the next render, so a
    // failure stays on screen until dismissed and a client that attaches
    // later is sent it.
    Render = 10,
    // A plug-in's own editor changed state (api/plugin_editor.h, protocol
    // 73): `track` the track's index, `frame` the slot, `insert` the
    // insert's model id, `flags` a PluginEditorStatus, `text` the reason of
    // a Failed or of a Closed the engine caused. Every state but Closed
    // stands per insert; a client that attaches later is sent those.
    PluginEditor = 11,
    // The audio devices and the one in use (api/audio_device.h, protocol
    // 78): `flags` an AudioDeviceState, `text` encode_audio_devices(). The
    // latest stands; a client that attaches later is sent it.
    AudioDevices = 12,
    // A loop preview stopped sounding (api/loop_preview.h, protocol 88):
    // `flags` a LoopPreviewEnd, `text` the file. Not standing.
    LoopPreviewEnded = 13,
    // LTC chase or generate (api/ltc_sync.h, protocol 97): `flags` the
    // status, mode and rate, `insert` the input and output channels, `frame`
    // the last timecode heard or sent, `text` a held refusal or why the sync
    // stopped. One stands from the engine's start; a client that attaches
    // later is sent it. 12 is protocol 78's (#852).
    LtcSync = 14,
    // The audio interfaces of the device set (ADR-0289, protocol 101):
    // flags 0, `text` encode_device_set() (api/device_set.h). One stands
    // from the engine's start; a client that attaches later is sent it.
    DeviceSet = 15,
    // Audio sources the engine cannot open, whose clips play silence
    // (api/missing_media.h, ADR-0301, protocol 104): `text`
    // encode_missing_media(), `frame` how many in all, flags 0. A standing
    // set, replaced whole when it changes; empty clears it. A client that
    // attaches later is sent the set that stands.
    MissingMedia = 16,
    // The mix agent staged, refused or committed something (ADR-0337,
    // api/agent_control.h, protocol 110): `insert` the agent session,
    // `frame` the sequence, `flags` an AgentVerdict, `text` tool, reason
    // and operation. Not standing: the interface keeps the audit list.
    AgentAudit = 17,
    // The agent session's state: `insert` the session, `frame` the staged
    // count, `flags` an AgentState, `text` the summary or held refusal. The
    // latest stands; a client that attaches later is sent it.
    AgentState = 18,
    // ADR-0380 U2 (protocol 126): a view, window, tool or selection command
    // the agent asked for, relayed for the interface to run on its own
    // registry (api/agent_ui_relay.h). Not standing.
    InterfaceCommand = 19,
    // The device the outputs play through and the one chosen for them
    // (api/audio_output.h, ADR-0248 amendment of 2026-12-27): `text`
    // encode_audio_output(), flags 0. The latest stands; a client that
    // attaches later is sent it. Sent only by an engine that announces
    // "audio.output". An interface built before it refuses the kind.
    AudioOutput = 20,
};

// EngineEvent::flags of a Consolidate.
inline constexpr uint32_t kConsolidateRunning = 0;
inline constexpr uint32_t kConsolidateDone = 1;       // the range is one region, one undo step
inline constexpr uint32_t kConsolidateFailed = 2;     // `text` says why; nothing changed
inline constexpr uint32_t kConsolidateCancelled = 3;  // nothing changed

// EngineEvent::flags of a SessionFolder.
inline constexpr uint32_t kFolderUntitled = 1u << 0;   // the engine made it ("Untitled <n>")
inline constexpr uint32_t kFolderReadOnly = 1u << 1;   // the medium refuses writes

// Where L came from. Append-only.
enum class LatencySource : uint32_t {
    None = 0,      // nothing measured, given or reported: L is 0
    Measured = 1,  // the loopback probe, now or kept for this machine
    Manual = 2,    // latency.set or --input-latency
    Backend = 3,   // AudioBackend::reported_latency(), the fallback
};
// What the probe is doing, or how its last measurement ended: Measured,
// or one of LatencyProbe's five failures. Append-only.
enum class LatencyStatus : uint32_t {
    Idle = 0,      // nothing measured since the engine started
    Measuring = 1,
    Measured = 2,
    NoSignal = 3,
    Unstable = 4,
    Discontinuity = 5,
    NoPort = 6,
    Cancelled = 7,
};
inline constexpr uint32_t kLastLatencySource = static_cast<uint32_t>(LatencySource::Backend);
inline constexpr uint32_t kLastLatencyStatus = static_cast<uint32_t>(LatencyStatus::Cancelled);
// A Latency event's flags: the source in the low byte, the status above it.
inline constexpr uint32_t latency_flags(LatencySource source, LatencyStatus status) {
    return static_cast<uint32_t>(source) | static_cast<uint32_t>(status) << 8;
}
inline constexpr LatencySource latency_source(uint32_t flags) {
    return static_cast<LatencySource>(flags & 0xFFu);
}
inline constexpr LatencyStatus latency_status(uint32_t flags) {
    return static_cast<LatencyStatus>((flags >> 8) & 0xFFu);
}

struct EngineEvent {
    EventKind kind = EventKind::Notice;
    int32_t track = -1;
    // TakeFailed: the take number. RecoveryOffer: how many takes.
    // SessionFolder: free bytes. Latency: L in frames. Consolidate: the
    // fraction rendered, in thousandths. 0 otherwise.
    uint64_t frame = 0;
    // PluginFault: the insert's model id. Latency: the outputs the probe
    // may use. Consolidate: the track's model id. 0 otherwise. Protocol 3.
    uint64_t insert = 0;
    std::string text;
    // SessionFolder: kFolder* bits. Latency: latency_flags(). 0 otherwise.
    // Protocol 16.
    uint32_t flags = 0;
};

// One change to the document, sent to every replica in revision order.
// Append-only enum.
enum class ModelUpdateKind : uint32_t {
    Op = 0,        // apply `bytes` (one encoded operation)
    Undo = 1,      // move the replica's own pointer back one step
    Redo = 2,      // and forward
    // Replace the replica with `bytes`: the document and its whole undo
    // window (common/model's encode_window), so undo and redo after it
    // apply on the replica as on the engine. Sent after Hello, on Resync and
    // after a Load, after its header and parts; one whose chunk table is
    // empty (no MIDI) comes alone.
    Snapshot = 3,
    // A Snapshot begins (protocol 10): `part_count` SnapshotParts follow,
    // `part_bytes` together, then the Snapshot. Nothing else reaches this
    // client in between. A replica refuses a header over its own cap.
    SnapshotHeader = 4,
    // One part of the window's chunk table, whole chunks, at most
    // wire::kMaxPartBytes; decoded and checked on its own as it arrives.
    SnapshotPart = 5,
};

struct ModelUpdate {
    ModelUpdateKind kind = ModelUpdateKind::Op;
    // The revision the document has after this update. A replica that
    // expected another one has missed something and asks to Resync.
    uint64_t revision = 0;
    // The oldest revision undo can still reach (ADR-0009 §1). The replica
    // evicts down to it and no further, so both sides offer the same undo.
    uint64_t undo_floor = 0;
    // Snapshot only: the id counter. The window holds it too; a replica
    // refuses a Snapshot whose fields and bytes disagree.
    uint64_t next_id = 0;
    std::string bytes;
    // Undo and Redo only: the label of the step undone or redone ("Paste",
    // "Record"), for the Edit menu's text. Display only. Protocol 4.
    std::string label;
    // SnapshotHeader only (protocol 10).
    uint64_t part_count = 0;
    uint64_t part_bytes = 0;
};

// --- the plugin catalog (ADR-0012 §8), protocol 3 ---------------------------

// Append-only enum. The model's PluginFormat spells the same two.
enum class PluginFormat : uint32_t { Lv2 = 0, Vst3 = 1 };

// How a plugin's code runs (ADR-0017 Y2). Append-only. Yabridge: a Windows
// VST3 bridged into a Linux bundle, running under Wine, which an interface
// shows as "Windows (Wine)". It is validated by the deadline there rather
// than by the buffer trap (Y4), and it costs a hop per block.
enum class PluginBridge : uint32_t { None = 0, Yabridge = 1 };

enum PluginParamFlag : uint32_t {
    kParamAutomatable = 1u << 0,
    kParamToggle = 1u << 1,
    kParamEnum = 1u << 2,
    kParamLogarithmic = 1u << 3,
    // Past the chain's kMaxParamsPerChain: not automatable from Sonora, still
    // saved in the plugin's own state.
    kParamPastCap = 1u << 4,
};
constexpr uint32_t kKnownParamFlags = (1u << 5) - 1;

// How an editor draws a parameter (ADR-0057). Append-only. Auto is every
// parameter before protocol 65: the editor chooses from flags and steps.
enum class PluginWidget : uint32_t {
    Auto = 0,
    Knob = 1,
    Fader = 2,
    Switch = 3,   // steps 2
    Choice = 4,   // steps >= 2, labels shown
};
constexpr uint32_t kLastWidget = static_cast<uint32_t>(PluginWidget::Choice);

// What a meter reads (ADR-0057). Append-only. The unit comes with the meter.
enum class PluginMeterKind : uint32_t {
    Other = 0,
    GainReduction = 1,   // dB, 0 or positive: the amount taken off
    InputLevel = 2,
    OutputLevel = 3,
};
constexpr uint32_t kLastMeterKind = static_cast<uint32_t>(PluginMeterKind::OutputLevel);

// A meter a plugin publishes through the telemetry region. `slot` is the
// place its value has in PluginTelemetry::meters and in the region's block.
struct PluginMeterInfo {
    uint32_t slot = 0;
    std::string id;      // stable, unique in the plugin: "gr", "in", "out"
    std::string name;
    std::string unit;    // "dB", "%"; empty when unitless
    uint32_t kind = 0;   // PluginMeterKind
    float min = 0.0f;    // the range an editor scales to
    float max = 1.0f;
    // MeterChannel. A Left and a Right of the same kind are one stereo meter,
    // drawn together, left first (ADR-0298).
    uint32_t channel = 0;
};

// A curve a plugin publishes: `points` samples of y over x, x spaced evenly
// in the log (x_log) or linear domain from x_min to x_max. An EQ's magnitude
// response is 128 points over 20 Hz .. 20 kHz in dB.
struct PluginCurveInfo {
    uint32_t slot = 0;   // PluginTelemetry::curves index
    std::string id;      // what PluginParam::curve_source names
    std::string name;
    std::string x_unit;
    std::string y_unit;
    uint32_t points = 0; // 2 .. 128
    bool x_log = true;
    float x_min = 0.0f;
    float x_max = 1.0f;
    float y_min = 0.0f;
    float y_max = 1.0f;
};

struct PluginParam {
    // Dense; equal to the entry's place in `params`. The order to show them
    // in, and nothing more: a change names its parameter by `key`.
    uint32_t index = 0;
    std::string key;       // the stable key the session file stores (ADR-0012 §6.1)
    std::string name;
    // Format-native, as the value a PluginParameterChange carries.
    float min = 0.0f;
    float max = 1.0f;
    float default_value = 0.0f;
    uint32_t flags = 0;    // PluginParamFlag
    // What the value is in: "dB", "Hz", "ms", "%"; empty when the plugin
    // does not say (LV2 units:unit, VST3 ParameterInfo::units).
    std::string unit;
    // 0: continuous. Otherwise the number of values it takes, evenly spaced
    // from min to max: 2 for a toggle, the choices of an enum (LV2
    // enumeration scale points, VST3 stepCount + 1). Never 1.
    uint32_t steps = 0;
    // Empty, or one label per step, in order from min ("Off", "Peak", "RMS").
    std::vector<std::string> labels;
    // ADR-0057, all three optional; absent is what every parameter was
    // before protocol 65.
    // The group an editor puts it in ("Compressor", "Output"); empty: none.
    std::string section;
    uint32_t widget = 0;   // PluginWidget
    // The PluginCurveInfo::id this parameter shapes (an EQ band's gain on
    // the response curve), so an editor can highlight and drag it there.
    std::string curve_source;
};

struct PluginInfo {
    PluginFormat format = PluginFormat::Lv2;
    std::string id;        // LV2 URI or VST3 class id: the model's PluginRef::id
    std::string name;
    std::string vendor;
    std::string version;
    // What a browser groups it by, as the plugin declares it, broadest
    // first: its LV2 classes' labels ("Dynamics", "Compressor"), or its VST3
    // subCategories split at '|' ("Fx", "Dynamics"). May be empty.
    std::vector<std::string> categories;
    uint32_t inputs = 0;   // audio channels
    uint32_t outputs = 0;
    // Side-chain key input channels (protocol 69, ADR-0058); 0: none, and an
    // insert of it cannot be keyed.
    uint32_t key_inputs = 0;
    // False when the scan refused the plugin; `refusal` says why, and an
    // AddInsert naming it is refused with the same words.
    bool usable = true;
    std::string refusal;
    bool has_editor = false;
    PluginBridge bridge = PluginBridge::None;
    std::vector<PluginParam> params;
    // ADR-0057: what the plugin publishes through the telemetry region.
    // Empty for a plugin that publishes nothing, a third-party one included.
    std::vector<PluginMeterInfo> meters;
    std::vector<PluginCurveInfo> curves;
    // ADR-0308 (protocol 107): how an editor arranges the panel; kind None
    // is the generic panel, what every entry was before.
    PluginBandLayout layout;
    // ADR-0367 (protocol 122): on a mono track this plugin makes the chain
    // stereo from its insert on (api/chain_width.h): 1 in and 2 out, or a
    // 2-in/2-out plugin whose descriptor declares it ("widen": true).
    bool widen = false;
};

// The most telemetry messages per second per insert the engine sends
// (ADR-0057): a meter does not need the audio rate, and a response curve of
// 128 floats at 30 Hz is about 15 KB/s.
constexpr uint32_t kTelemetryMaxHz = 30;

// A drag handle of an editor's graph (ADR-0272, protocol 95), as the
// plugin's response model declares it: which parameters a gesture on it
// edits, by PluginParam::index, -1 for none. Append-only kinds.
enum class PluginNodeKind : uint32_t { Band = 0, Threshold = 1, Knee = 2, Ceiling = 3 };
constexpr uint32_t kLastNodeKind = static_cast<uint32_t>(PluginNodeKind::Ceiling);
struct PluginGraphNode {
    uint32_t kind = 0;      // PluginNodeKind
    int32_t band = -1;
    float x = 0.0f;         // in the curve's x unit (Hz; input dB)
    float y = 0.0f;         // and y unit (dB)
    int32_t x_param = -1;   // horizontal drag
    int32_t y_param = -1;   // vertical drag
    int32_t q_param = -1;   // the wheel
    int32_t on_param = -1;  // a double-click toggles it
    bool active = true;     // false: drawn hollow
};

// An insert's live meters and curves, engine to client, read from the
// telemetry region on the control thread. The descriptors are in the
// catalog; this carries values only. Protocol 65.
struct PluginTelemetry {
    uint64_t insert = 0;     // the insert's model id
    uint32_t sequence = 0;   // the plugin's frame count; a repeat is not sent
    uint32_t meter_mask = 0; // bit n: meters[n] is a published value
    std::vector<float> meters;               // by PluginMeterInfo::slot, at most 16
    std::vector<std::vector<float>> curves;  // by PluginCurveInfo::slot, at most 4
    // Protocol 95 (ADR-0272), each empty when not sent. The spectrum of the
    // insert's input and output, kSpectrumBins values in dB full scale on
    // log-spaced centres (api/plugin_graphs.h); sent only
    // while a client watches the insert (plugin.graph.watch) and the
    // plugin feeds its spectrum tap.
    std::vector<float> spectrum_pre;
    std::vector<float> spectrum_post;
    // Meter slot 0 (gain reduction, dB) sampled by the engine at
    // kTelemetryMaxHz, oldest first, at most kGrHistoryPoints (4 s).
    std::vector<float> gr_history;
    // The graph's drag handles, at most kMaxGraphNodes (api/plugin_graphs.h);
    // published with the curves, so they follow a parameter change.
    std::vector<PluginGraphNode> nodes;
};


// Every plugin the engine can host, as its last scan found them. Sent after
// the Snapshot when a client connects, and again after a rescan; each one
// replaces the last.
struct PluginCatalog {
    uint64_t generation = 0;   // bumped by every scan
    std::vector<PluginInfo> plugins;
};

// What one poll() hands over, appended in arrival order per kind.
struct Inbox {
    std::vector<CommandReply> replies;
    std::vector<EngineEvent> events;
    std::vector<ModelUpdate> model;
    std::vector<PluginCatalog> catalogs;
    std::vector<PluginTelemetry> telemetry;
    std::vector<EngineSettingsReport> settings;   // protocol 71
    std::vector<BalanceSpectra> balance;          // protocol 135

    void clear() {
        replies.clear();
        events.clear();
        model.clear();
        catalogs.clear();
        telemetry.clear();
        settings.clear();
        balance.clear();
    }
};

}  // namespace sonora::api
