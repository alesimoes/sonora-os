# Plan: live-agent-full-mix - an AI agent does a complete mix on the open Sonora

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-12-15
ADR: ADR-0380 (proposed; `brain/decisions/ADR-0380-live-agent-full-parity.md`).
Protocol: one bump, `PROTO_TBD` placeholder; the coordinator reserves the number (main is 124).

## 1. Goal and user experience  (architect)
Sonora is open. The owner's agent connects through the installed tool server
with the launch token and has the full capability set from its first call,
with no window or approval (owner, 2026-12-15): parity with the UI and
sonora-ctl (Appendix A). It creates/deletes tracks, buses, sends, VCAs,
folders, groups; adds/removes/reorders/bypasses inserts and sets params;
region split, trim, move, gain, fades, crossfades, playlists, comps, markers,
automation, tempo; routing and I/O; imports a WAV by path into a new or given
track; bounces; saves; undo/redo; plugin scan. Each commit = one undo step,
summary lists removed objects. Only irreversible file acts (trash purge,
overwrite on save-as/bounce/stems) wait for the owner's agent.approve.
Excluded (reasons in Appendix A): carriers, `agent.approve/reject` (the
owner's), `app.quit`, forged takes, features Sonora lacks (MIDI - stays out of
scope until Sonora has it - AAF, surround, binaural, video).
Acceptance: QA 8.1 runs a complete mix on an open session without a relaunch or a dialog.

## 2. Design  (visual-designer)
N/A - no new screen; the existing Agent panel shows the profile as Full.

## 3. Contracts and integrations  (architect + rt-engineer) - PR 1, alone
- `contracts/api/include/sonora/api/agent_policy.h`: `kAgentHeldFileActs`
  (trash purge, overwrite on save-as/bounce/stems) replaces the per-act hold
  of `kAgentDestructiveCommands`, which becomes the "listed as Removed" set;
  AddSource leaves `kAgentNeverOps` only as an engine-minted op (flag on the
  staged op); MIDI ops stay never.
- `agent_control.h`: Full is the default request; held-file-act reply flag;
  commit summary carries the Removed list. Wire + golden; `messages.h`
  `kProtocolVersion = PROTO_TBD`.
- Schemas `docs/protocol/ssp/v1/`: `source.import_file`, `insert.add` (args
  uri/slot), `insert.replace`, `ui.command`, `sync.tracks`; `coverage.json`
  reclassified per Appendix A.
- Fake (`contracts/api/testing/src/fake_agent_session.cpp`): Full default,
  held file acts, Removed list. Tests `contracts/api/tests/test_agent_full_default.cpp`
  (begin without profile -> Full; no token -> refused; held file act ->
  AwaitingReview, agent's own approve -> `kAgentOperatorOnly`; old begin decodes).
Acceptance: `ctest -L api` green; `tools/pre-pr.sh` clean.

## 4. DAW core  (rt-engineer) - nothing on the audio thread
- E0 Full default: `AgentGrant.full = true` at launch (`engine/control`),
  tool server default `--profile full`; held file acts in `agent_commands.cpp`.
- E2 command-to-op staging: every document-editing id (Appendix A slice E2)
  becomes model ops in the job Compound, files per domain:
  `agent_cmd_tracks.cpp`, `agent_cmd_edit.cpp`, `agent_cmd_regions.cpp`.
  Commit summary lists Removed.
- E3 media and render: `source.import_file` stages AddSource(+AddTrack)+PlaceRegion;
  bounce/stems to a new file run at once, overwrite held. Import on the
  control/worker thread, never audio or disk-writer thread.
Acceptance: `ctest -L control` green; RTSan on the PR clean.

## 5. Plugins, DSP, host
N/A - no processor change; scan/load via `plugin.rescan`, `insert.add` uri.

## 6. UI  (ui-engineer)
U2: `ui.command` relay: the interface runs the view/window/keymap ids the
agent names (Appendix A "ui.command"). Panel text: profile Full by default.
Acceptance: `ctest -L ui_agent` and the qt agent window test pass.

## 7. Tests  (tester)
- Contract: section 3 tests.
- Engine: `test_agent_cmd_*.cpp` one per E2 file (command -> ops, one undo,
  Removed listed), `test_agent_import_file.cpp`, `test_agent_held_file_acts.cpp`.
- Tool server: `test_conformance.cpp` checks every coverage row with a tool is
  registered (fails today on insert.add); insert.add/replace in `test_write_mix_tools.cpp`.
- Wire: `engine/control/tests/test_agent_server.cpp`: tokenless client refused;
  token client runs track.delete then undo restores it in one step.
Labels: api, control, agent_tools, ui_agent. No wall-clock waits.

## 8. QA  (tester)
8.1 Open session, connect agent: import a rendered WAV by path to a new track,
bus + sends, inserts add/reorder/remove, region gain on hits, folder, delete a
track, bounce; each commit undoes in one step, summary lists the deleted
track; no dialog appears. 8.2 Bounce over an existing file: held until the
owner approves. 8.3 While recording: only transport.stop. 8.4 No token: refused.

## 9. Quality checks
RTSan on control targets; rt-safety-auditor on E0-E3. code-reviewer: no tool
bypasses staging; every document command reaches one undo step. Files < 500
lines. Docs: `docs/protocol/ssp/mcp-server.md` (Profiles, Refusal words),
`docs/user/mix-agent.md` (what the agent can do, how to undo).

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`.claude/context/model-contracts.md`, `engine-rt.md`, `ui.md`.

## 11. Dependencies and order
PR 1 (contract) -> PR 2 "agent: full by default, insert.add, import by path,
bounce" (E0, E3, T1, D1) -> PR 3 "agent: parity with the interface command
surface" (E2, T2, U2). PR 3 starts from PR 1 and rebases on PR 2.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C0 contract for the full tool set | rt-engineer | M | high | opus | feat-lam-contract | origin/main | contracts/api, docs/protocol/ssp/v1, ADR-0380 |
| E0 Full default + held file acts | rt-engineer | S | high | opus | feat-lam/e0 | C0 | engine/control agent_session.cpp, agent_commands.cpp, tools/agent/main.cpp |
| E3 import + bounce | rt-engineer | M | high | opus | feat-lam/e3 | C0 | engine/control agent_import* |
| T1 tool server gaps | rt-engineer (tools/agent) | M | med | sonnet | feat-lam/t1 | C0 | tools/agent/ssp insert.add/replace, write_media.cpp, conformance |
| D1 docs | docs | S | low | haiku | feat-lam/d1 | C0 | docs/protocol/ssp/mcp-server.md, docs/user/mix-agent.md |
| E2a tracks/structure cmds | rt-engineer | L | high | opus | feat-lam-parity/e2a | PR 2 | agent_cmd_tracks.cpp |
| E2b edit/region/clip cmds | rt-engineer | L | high | opus | feat-lam-parity/e2b | PR 2 | agent_cmd_edit.cpp, agent_cmd_regions.cpp |
| T2 remaining tools | rt-engineer (tools/agent) | L | med | sonnet | feat-lam-parity/t2 | PR 2 | tools/agent/ssp (sync.tracks, explicit-range edits, ui.command) |
| U2 ui.command relay | ui-engineer | M | med | sonnet | feat-lam-parity/u2 | PR 2 | ui/qt command relay |
| Q tests/QA | tester | M | med | sonnet | per PR | - | section 7, QA 8 |
Integrator: `integrator` (sonnet) per feature PR.
Titles: PR1 "contracts: agent full tool set (ADR-0380)"; PR2 and PR3 as above.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Irreversible file acts (trash purge, overwrite on save-as/bounce/stems) without approval too? | Keep per-act approval for those few irreversible file acts |
| Import path roots | Any absolute path readable by the user, copied into the session; 4 GB cap; formats of ADR-0378 |
| Device/rate commands | Admitted, refused while recording |
| Budget | ADR-0341 Full budget (4096 ops / 5000 calls / 200 renders / 4 h) |
| MIDI | Stays out of scope until Sonora has it (owner) |
| Token leak now means Full | Accepted; token stays per launch, local socket only |
| Import time on USB storage during playback | Unverified; researcher measures (ADR-0380 Unverified) |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into its feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines

## Appendix A. Capability table (generated from coverage.json, 2026-12-15)
Rows with a tool exist in coverage; the conformance test (T1) proves each is
registered. Slice "-" = works once Full is the default (E0).

| Capability (catalogue id / op / wire) | Source | Agent tool | Profile | Slice |
|---|---|---|---|---|
| `AddBus` | op | bus.add | Careful+Full | - |
| `AddInsert` | op | insert.add | Careful+Full | T1 |
| `AddMarker` | op | marker.add | Full | - |
| `AddMidiSource` | op | none: EXCLUDED - out_of_scope_midi (owner): MIDI stays out of scope until Sonora has it | - | - |
| `AddPlaylist` | op | track.playlist_new | Full | - |
| `AddSend` | op | send.add | Careful+Full | - |
| `AddSource` | op | source.import_file (engine mints AddSource from the copied file) | Full | E3 |
| `AddTrack` | op | track.new | Full | - |
| `Compound` | op | none: EXCLUDED - carrier; its members have rows | - | - |
| `DuplicatePlaylist` | op | track.playlist_duplicate | Full | - |
| `DuplicateTrack` | op | track.duplicate | Full | - |
| `EditAutomation` | op | automation.edit | Full | - |
| `EditMidi` | op | none: EXCLUDED - out_of_scope_midi (owner): MIDI stays out of scope until Sonora has it | - | - |
| `ModelAction::Apply` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `ModelAction::DiscardAutosave` | wire | session.discard_autosave | Full | - |
| `ModelAction::FlushPluginState` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `ModelAction::Load` | wire | session.open | Full | - |
| `ModelAction::LoadPart` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `ModelAction::Redo` | wire | edit.redo | Full | - |
| `ModelAction::Resync` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `ModelAction::Save` | wire | app.save | Full | - |
| `ModelAction::SaveAs` | wire | app.save_as | Full | - |
| `ModelAction::Undo` | wire | edit.undo | Full | - |
| `MoveInsert` | op | insert.move | Careful+Full | - |
| `MoveMarker` | op | marker.move | Full | - |
| `MoveRegion` | op | region.move | Full | - |
| `PlaceMidiRegion` | op | none: EXCLUDED - out_of_scope_midi (owner): MIDI stays out of scope until Sonora has it | - | - |
| `PlaceRegion` | op | region.place | Full | - |
| `RecordLoopTake` | op | none: EXCLUDED - a take is audio from the input; transport.record makes it | - | - |
| `RecordTake` | op | none: EXCLUDED - a take is audio from the input; transport.record makes it | - | - |
| `RelinkSource` | op | session.relink | Full | - |
| `RemoveBus` | op | bus.remove | Careful+Full | - |
| `RemoveCrossfade` | op | crossfade.remove | Full | - |
| `RemoveFolder` | op | folder.dissolve | Full | - |
| `RemoveGroup` | op | group.dissolve | Full | - |
| `RemoveInsert` | op | insert.remove | Careful+Full | - |
| `RemoveMarker` | op | marker.remove | Full | - |
| `RemovePlaylist` | op | track.playlist_delete_unused | Full | - |
| `RemoveRegion` | op | edit.clear | Full | - |
| `RemoveSend` | op | send.remove | Careful+Full | - |
| `RemoveTrack` | op | track.delete | Full | - |
| `RemoveVca` | op | vca.delete | Full | - |
| `ReorderTracks` | op | track.move_up | Full | - |
| `ReplaceInsert` | op | insert.replace | Full | - |
| `RouteToHardware` | op | route.set_hardware | Full | - |
| `SetActivePlaylist` | op | track.playlist_choose | Full | - |
| `SetBusMix` | op | bus.set | Careful+Full | - |
| `SetBusPath` | op | bus.set | Careful+Full | - |
| `SetClipGroup` | op | clip.group | Full | - |
| `SetCrossfade` | op | crossfade.set | Full | - |
| `SetFade` | op | region.fade | Full | - |
| `SetFolder` | op | folder.set | Careful+Full | - |
| `SetGroup` | op | group.set | Careful+Full | - |
| `SetInsertActive` | op | insert.active | Full | - |
| `SetInsertBypass` | op | insert.bypass | Careful+Full | - |
| `SetInsertKey` | op | insert.key | Full | - |
| `SetInsertParams` | op | insert.set_params | Careful+Full | - |
| `SetInsertState` | op | insert.state | Full | - |
| `SetMidiRouting` | op | none: EXCLUDED - out_of_scope_midi (owner): MIDI stays out of scope until Sonora has it | - | - |
| `SetMix` | op | strip.set | Careful+Full | - |
| `SetMonitorBus` | op | monitor.set | Full | - |
| `SetOutput` | op | route.set_output | Careful+Full | - |
| `SetPlaylistName` | op | track.playlist_rename | Full | - |
| `SetPlaylistRegions` | op | sync.tracks (planner as a tool) | Full | T2 |
| `SetRegionColour` | op | region.colour | Full | - |
| `SetRegionGain` | op | region.gain | Full | - |
| `SetRegionName` | op | region.rename | Full | - |
| `SetRegionSources` | op | sample.edit | Full | - |
| `SetSendMix` | op | send.set | Careful+Full | - |
| `SetSettings` | op | session.settings | Full | - |
| `SetTrackColour` | op | strip.colour | Careful+Full | - |
| `SetTrackName` | op | strip.rename | Careful+Full | - |
| `SetVca` | op | vca.set | Careful+Full | - |
| `SetVcaMix` | op | vca.set | Careful+Full | - |
| `ShiftRegions` | op | region.shift | Full | - |
| `SplitRegion` | op | region.split | Full | - |
| `TrimRegion` | op | region.trim | Full | - |
| `aaf.export` | guard | none: EXCLUDED - feature does not exist in Sonora | - | - |
| `about.get` | command | generated command tool about.get | Full | T2 |
| `agent.apply` | command | none: EXCLUDED - carrier; its members have rows | - | - |
| `agent.approve` | command | none: EXCLUDED - the owner's decision; an agent approving itself defeats the grant | - | - |
| `agent.begin` | command | agent.begin | Full | - |
| `agent.command` | command | none: EXCLUDED - carrier; its members have rows | - | - |
| `agent.commit` | command | agent.commit | Full | - |
| `agent.diff` | command | agent.diff | Full | - |
| `agent.measure` | command | measure.render | Full | - |
| `agent.note` | command | agent.note | Full | - |
| `agent.read` | command | session.read | Full | - |
| `agent.reject` | command | none: EXCLUDED - the owner's decision; an agent approving itself defeats the grant | - | - |
| `agent.rollback` | command | agent.rollback | Full | - |
| `analyze.reference_fx` | guard | analyze.reference_fx | Full | - |
| `app.new_from_template` | command | app.new_from_template | Full | - |
| `app.quit` | command | none: EXCLUDED - stops the engine the agent talks to | - | - |
| `app.save` | command | app.save | Full | - |
| `app.save_as` | command | app.save_as | Full | - |
| `app.save_as_template` | command | app.save_as_template | Full | - |
| `app.save_copy_in` | command | app.save_copy_in | Full | - |
| `audio.device.list` | command | generated command tool audio.device.list | Full | T2 |
| `audio.device.select` | command | generated command tool audio.device.select | Full | T2 |
| `audio.elastic` | command | audio.elastic | Full | - |
| `automation.clear_lane` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `automation.clear_track` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `automation.dip` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `automation.dip.repeat` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `automation.lane_fit` | command | generated command tool automation.lane_fit | Full | T2 |
| `automation.lane_zoom_in` | command | generated command tool automation.lane_zoom_in | Full | T2 |
| `automation.lane_zoom_out` | command | generated command tool automation.lane_zoom_out | Full | T2 |
| `automation.snapshot` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `automation.thin` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `automation.toggle_follows_edit` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `automation.write_selection` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `binaural` | guard | none: EXCLUDED - feature does not exist in Sonora | - | - |
| `click.set_level` | command | click.set_level | Full | - |
| `click.set_output` | command | click.set_output | Full | - |
| `click.toggle_mute` | command | click.toggle_mute | Full | - |
| `clip.gain` | command | clip.gain | Full | E2 |
| `clip.gain_down` | command | clip.gain_down | Full | E2 |
| `clip.gain_line_clear` | command | clip.gain_line_clear | Full | E2 |
| `clip.gain_point` | command | clip.gain_point | Full | E2 |
| `clip.gain_point_remove` | command | clip.gain_point_remove | Full | E2 |
| `clip.gain_render` | command | clip.gain_render | Full | E2 |
| `clip.gain_up` | command | clip.gain_up | Full | E2 |
| `clip.group` | command | clip.group | Full | E2 |
| `clip.loop` | command | clip.loop | Full | E2 |
| `clip.ungroup` | command | clip.ungroup | Full | E2 |
| `clip.unloop` | command | clip.unloop | Full | E2 |
| `comp.copy_to_main` | command | comp.copy_to_main | Full | E2 |
| `comp.new` | command | comp.new | Full | E2 |
| `comp.toggle_lanes` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `comp.toggle_quick_swipe` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `devices.list` | command | generated command tool devices.list | Full | T2 |
| `devices.measure_latency` | command | generated command tool devices.measure_latency | Full | T2 |
| `devices.set_master` | command | generated command tool devices.set_master | Full | T2 |
| `edit.clear` | command | edit.clear | Full | E2 |
| `edit.consolidate` | command | edit.consolidate | Full | E2 |
| `edit.copy` | command | edit.copy | Full | E2 |
| `edit.copy_range_down` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `edit.copy_range_up` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `edit.cursor_next_clip_boundary` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.cursor_prev_clip_boundary` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.cut` | command | edit.cut | Full | E2 |
| `edit.delete_time` | command | edit.delete_time | Full | E2 |
| `edit.duplicate` | command | edit.duplicate | Full | E2 |
| `edit.fade_selection` | command | edit.fade_selection | Full | E2 |
| `edit.fade_to_end` | command | edit.fade_to_end | Full | E2 |
| `edit.fade_to_start` | command | edit.fade_to_start | Full | E2 |
| `edit.fades` | command | edit.fades | Full | E2 |
| `edit.fades_remove` | command | edit.fades_remove | Full | E2 |
| `edit.heal_separation` | command | edit.heal_separation | Full | E2 |
| `edit.insert_time` | command | edit.insert_time | Full | E2 |
| `edit.mode.grid` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.mode.next` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.mode.shuffle` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.mode.slip` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.mode.spot` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `edit.move_range_down` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `edit.move_range_up` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `edit.paste` | command | edit.paste | Full | E2 |
| `edit.redo` | command | edit.redo | Full | E2 |
| `edit.remove_unused_tracks` | command | generated command tool edit.remove_unused_tracks | Full | T2 |
| `edit.repeat` | command | edit.repeat | Full | E2 |
| `edit.select_all` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `edit.separate_at_selection` | command | edit.separate_at_selection | Full | E2 |
| `edit.spot` | command | edit.spot | Full | E2 |
| `edit.strip_silence` | command | edit.strip_silence | Full | E2 |
| `edit.sync_tracks` | command | sync.tracks (planner as a tool) | Full | T2 |
| `edit.trim_end_to_insertion` | command | edit.trim_end_to_insertion | Full | E2 |
| `edit.trim_start_to_insertion` | command | edit.trim_start_to_insertion | Full | E2 |
| `edit.undo` | command | edit.undo | Full | E2 |
| `engine.rate.switch` | command | generated command tool engine.rate.switch | Full | T2 |
| `focus.commands` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `folder.dissolve` | command | folder.dissolve | Full | E2 |
| `folder.new` | command | folder.new | Full | E2 |
| `group.dissolve` | command | group.dissolve | Full | E2 |
| `group.new` | command | group.new | Full | E2 |
| `group.toggle_suspend` | command | group.toggle_suspend | Full | E2 |
| `latency.cancel` | command | latency.cancel | Full | - |
| `latency.measure` | command | latency.measure | Full | - |
| `latency.set` | command | latency.set | Full | - |
| `loop.preview.start` | command | loop.preview.start | Full | - |
| `loop.preview.stop` | command | loop.preview.stop | Full | - |
| `loudness.monitor.reset` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `loudness.monitor.source` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `marker.add` | command | marker.add | Full | E2 |
| `marker.recall` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `meters.reset` | command | meters.reset | Full | - |
| `mix.bounce` | command | mix.bounce | Full | - |
| `mix.bounce_cancel` | command | mix.bounce_cancel | Full | - |
| `mix.features` | command | mix.features | Full | - |
| `mix.plan.ab` | command | mix.plan.ab | Full | - |
| `mix.plan.apply` | command | none: EXCLUDED - the assistant's carrier; the agent stages the same ops itself | - | - |
| `mix.plan.propose` | command | plan.propose | Full | - |
| `mix.refx.register` | command | none: EXCLUDED - carrier; its members have rows | - | - |
| `mix.stems` | command | mix.stems | Full | - |
| `nudge.back` | command | nudge.back | Full | - |
| `nudge.forward` | command | nudge.forward | Full | - |
| `nudge.value.next` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `pitch.edit` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `plugin.block` | command | plugin.block | Full | - |
| `plugin.editor.close` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `plugin.editor.open` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `plugin.file.get` | command | plugin.file.get | Full | - |
| `plugin.file.set` | command | plugin.file.set | Full | - |
| `plugin.graph.unwatch` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `plugin.graph.watch` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `plugin.rescan` | command | plugin.rescan | Full | - |
| `plugin.retry` | command | plugin.retry | Full | - |
| `plugin.unblock` | command | plugin.unblock | Full | - |
| `region.colour` | command | region.colour | Full | E2 |
| `region.rename` | command | region.rename | Full | E2 |
| `sample.draw` | command | sample.draw | Full | E2 |
| `sample.edit` | command | sample.edit | Full | E2 |
| `sample.fade_in` | command | sample.fade_in | Full | E2 |
| `sample.fade_out` | command | sample.fade_out | Full | E2 |
| `sample.gain` | command | sample.gain | Full | E2 |
| `sample.invert` | command | sample.invert | Full | E2 |
| `sample.normalize` | command | sample.normalize | Full | E2 |
| `sample.repair` | command | sample.repair | Full | E2 |
| `sample.reverse` | command | sample.reverse | Full | E2 |
| `sample.silence` | command | sample.silence | Full | E2 |
| `session.consolidate` | command | session.consolidate | Full | - |
| `session.consolidate_cancel` | command | session.consolidate_cancel | Full | - |
| `session.import_audio` | command | session.import_audio | Full | - |
| `session.key` | command | session.key | Full | - |
| `session.leave_recovered` | command | session.leave_recovered | Full | - |
| `session.place_recovered` | command | session.place_recovered | Full | - |
| `session.remove_unused_audio` | command | generated command tool session.remove_unused_audio | Full | T2 |
| `session.trash.list` | command | generated command tool session.trash.list | Full | T2 |
| `session.trash.purge` | command | generated command tool session.trash.purge | Full | T2 |
| `session.trash.restore` | command | generated command tool session.trash.restore | Full | T2 |
| `session.unused.page` | command | generated command tool session.unused.page | Full | T2 |
| `session.unused.remove` | command | generated command tool session.unused.remove | Full | T2 |
| `session.unused.scan` | command | generated command tool session.unused.scan | Full | T2 |
| `slot.browse` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `slot.bypass` | command | excluded (system): edits the insert outside the job; insert.* tools stage it | - | review |
| `slot.compare` | command | excluded (system): edits the insert outside the job; insert.* tools stage it | - | review |
| `slot.editor` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `slot.move_down` | command | excluded (system): edits the insert outside the job; insert.* tools stage it | - | review |
| `slot.move_up` | command | excluded (system): edits the insert outside the job; insert.* tools stage it | - | review |
| `slot.next` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `slot.previous` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `slot.remove` | command | excluded (system): edits the insert outside the job; insert.* tools stage it | - | review |
| `surround` | guard | none: EXCLUDED - feature does not exist in Sonora | - | - |
| `sync.ltc.set` | command | sync.ltc.set | Full | - |
| `tempo.edit` | command | tempo.edit | Full | E2 |
| `tempo.redo` | command | generated command tool tempo.redo | Full | T2 |
| `tempo.track` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tempo.undo` | command | generated command tool tempo.undo | Full | T2 |
| `tool.grab` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.grab.object` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.grab.separation` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.grab.time` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.mode.next` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.next` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.pencil` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.scrub` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.select` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.smart` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.trim` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.trim.loop` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.trim.standard` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.trim.tce` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `tool.zoom` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.arm` | command | track.arm | Full | E2 |
| `track.arm_all` | command | track.arm_all | Full | E2 |
| `track.colour` | command | track.colour | Full | E2 |
| `track.combine_stereo` | command | track.combine_stereo | Full | E2 |
| `track.commit` | command | track.commit | Full | E2 |
| `track.delete` | command | track.delete | Full | E2 |
| `track.disarm` | command | track.disarm | Full | E2 |
| `track.disarm_all` | command | track.disarm_all | Full | E2 |
| `track.duplicate` | command | track.duplicate | Full | E2 |
| `track.freeze` | command | track.freeze | Full | E2 |
| `track.height` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.height_down` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.height_fit` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.height_up` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.hide` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.hpf.toggle` | command | track.hpf.toggle | Full | E2 |
| `track.lpf.toggle` | command | track.lpf.toggle | Full | E2 |
| `track.move_down` | command | track.move_down | Full | E2 |
| `track.move_up` | command | track.move_up | Full | E2 |
| `track.new` | command | track.new | Full | E2 |
| `track.playlist_choose` | command | track.playlist_choose | Full | E2 |
| `track.playlist_delete_unused` | command | track.playlist_delete_unused | Full | E2 |
| `track.playlist_duplicate` | command | track.playlist_duplicate | Full | E2 |
| `track.playlist_new` | command | track.playlist_new | Full | E2 |
| `track.playlist_rename` | command | track.playlist_rename | Full | E2 |
| `track.process_selection` | command | track.process_selection | Full | E2 |
| `track.rename` | command | track.rename | Full | E2 |
| `track.render_cancel` | command | track.render_cancel | Full | E2 |
| `track.select` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `track.select_next` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `track.select_previous` | command | same id with explicit tracks/range args | Full | E2/T2 |
| `track.show_all` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `track.split_mono` | command | track.split_mono | Full | E2 |
| `track.step_automation_mode` | command | track.step_automation_mode | Full | E2 |
| `track.toggle_arm` | command | track.toggle_arm | Full | E2 |
| `track.toggle_input_monitor` | command | track.toggle_input_monitor | Full | E2 |
| `track.toggle_mute` | command | track.toggle_mute | Full | E2 |
| `track.toggle_record_safe` | command | track.toggle_record_safe | Full | E2 |
| `track.toggle_solo` | command | track.toggle_solo | Full | E2 |
| `track.toggle_track_punch` | command | track.toggle_track_punch | Full | E2 |
| `track.unfreeze` | command | track.unfreeze | Full | E2 |
| `transport.clear_punch` | command | transport.clear_punch | Full | - |
| `transport.cycle_selection` | command | transport.cycle_selection | Full | - |
| `transport.fast_forward` | command | transport.fast_forward | Full | - |
| `transport.go_to_end` | command | transport.go_to_end | Full | - |
| `transport.locate` | command | transport.locate | Full | - |
| `transport.play` | command | transport.play | Full | - |
| `transport.play_half_speed` | command | transport.play_half_speed | Full | - |
| `transport.playback_start` | command | generated command tool transport.playback_start | Full | T2 |
| `transport.playback_stop` | command | generated command tool transport.playback_stop | Full | T2 |
| `transport.punch` | command | transport.punch | Full | - |
| `transport.punch_selection` | command | transport.punch_selection | Full | - |
| `transport.record` | command | transport.record | Full | - |
| `transport.record_ready` | command | transport.record_ready | Full | - |
| `transport.return_to_zero` | command | transport.return_to_zero | Full | - |
| `transport.rewind` | command | transport.rewind | Full | - |
| `transport.set_post_roll` | command | transport.set_post_roll | Full | - |
| `transport.set_pre_roll` | command | transport.set_pre_roll | Full | - |
| `transport.stop` | command | transport.stop | Full | - |
| `transport.toggle_click` | command | transport.toggle_click | Full | - |
| `transport.toggle_count_off` | command | transport.toggle_count_off | Full | - |
| `transport.toggle_cycle` | command | transport.toggle_cycle | Full | - |
| `transport.toggle_input_only` | command | transport.toggle_input_only | Full | - |
| `transport.toggle_loop` | command | transport.toggle_loop | Full | - |
| `transport.toggle_loop_record` | command | transport.toggle_loop_record | Full | - |
| `transport.toggle_play` | command | transport.toggle_play | Full | - |
| `transport.toggle_pre_post_roll` | command | transport.toggle_pre_post_roll | Full | - |
| `transport.toggle_quick_punch` | command | transport.toggle_quick_punch | Full | - |
| `transport.toggle_record` | command | transport.toggle_record | Full | - |
| `transport.varispeed` | command | transport.varispeed | Full | - |
| `vca.delete` | command | vca.delete | Full | E2 |
| `vca.new` | command | vca.new | Full | E2 |
| `video` | guard | none: EXCLUDED - feature does not exist in Sonora | - | - |
| `window.bounce` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.config_recall` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.config_store` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.configurations` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.event_list` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.groups_list` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.latency` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.loops` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.memory_locations` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.preferences` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.session_trash` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.step_sequencer` | command | none: EXCLUDED - out_of_scope_midi (owner): MIDI stays out of scope until Sonora has it | - | - |
| `window.toggle_mix_edit` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.tracks_list` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.transport` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `window.undo_history` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `wire::CommandRequest` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `wire::EngineSettingsSet` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `wire::ModelRequest` | wire | none: EXCLUDED - carrier; its members have rows | - | - |
| `wire::ParameterChange` | wire | strip.set | Full | - |
| `wire::PluginParameterChange` | wire | insert.set_params | Full | - |
| `zoom.fit_selection` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `zoom.fit_session` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `zoom.in` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `zoom.out` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `zoom.toggle` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `zoom.vertical_in` | command | ui.command (relayed to the interface) | Full | T2/U2 |
| `zoom.vertical_out` | command | ui.command (relayed to the interface) | Full | T2/U2 |
