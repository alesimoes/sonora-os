<!-- D1 draft (agent-proto/d1). Depends on unmerged slices: C3 (destructive approval), T2/T3a-f (tools), U1 (panel token and approvals), CONF (conformance). T1-B, COV and E1 are merged into agent-proto/feature, not yet on main. Statements marked [pending] are not yet on feature. -->
# Sonora Session Protocol: MCP server reference

Developer reference for `sonora-agent-tools`, the MCP server that carries
`ssp/1`. The protocol overview is in [README.md](README.md); the user view is in
[docs/user/mix-agent.md](../../user/mix-agent.md). Decisions: ADR-0332 (the
local `claude -p`), ADR-0337 (protocol), ADR-0338 (safety), ADR-0341 (full
coverage, profiles). Connecting Claude or katana, the smoke test and
troubleshooting: [clients.md](clients.md).

## Status on main

| Piece | Where | State |
|---|---|---|
| ADR-0332, 0337, 0338, 0341 | `brain/decisions/` | on main |
| Contract, protocol 111 (C2) | `contracts/api/include/sonora/api/agent_control.h`, `agent_policy.h`, `messages.h` | on main (f05f88d49) |
| Fake agent session | `contracts/api/testing/include/sonora/api/fake_agent_session.h` | on main |
| Schemas and examples (seeded) | `docs/protocol/ssp/v1/` | on main; `coverage.json` seeded, `complete: false` |
| Server `sonora-agent-tools` | `tools/agent/` | merged into `agent-proto/feature` (T1-B, CFG); not yet on main |
| Coverage test and generated command schemas | `contracts/api/tests/test_agent_tools_coverage.cpp`, `gen_ssp_command_tools.cpp` | merged into `agent-proto/feature` (COV); `coverage.json` `complete: false`, 15 ids pending |
| Read and write tools | `tools/agent/ssp/` | [pending] T2, T3a-f |
| Engine session, profiles, `agent.command`, recording hold | `engine/control/src/agent_*.cpp` | merged into `agent-proto/feature` (E1); not yet on main |
| Panel: profile chooser, approvals | `ui/agent` | [pending] U1 |

Until the pending rows merge, the tool list below is the planned surface, not
what a running server exposes.

## Transport

- MCP over stdio, JSON-RPC 2.0, one message per line. Logs go to stderr only.
- The client starts `sonora-agent-tools` with the environment, and the server
  exits when stdin closes.
- `--jsonl` offers the same tools without MCP framing, for scripts and tests.
- The server speaks to the engine over the local control socket with the
  capability `agent.control` and the per-launch token.
- The server key in the client config must be `sonora`: Claude Code names each
  tool `mcp__<key>__<tool>` (ADR-0332 research note, 2026-11-21).

## Tool names and annotations

- The ssp id keeps its dots (`send.add`) and names the schema file
  (`send.add.schema.json`).
- The MCP `name` replaces every `.` with `_` (`send_add`). The mapping is one
  function in the server. No ssp id has `_` next to a dot, so it is one to one.
- Every tool carries `annotations`: `readOnlyHint`, `destructiveHint`,
  `idempotentHint`, `openWorldHint` (always `false`).
- `destructiveHint` is true for a tool that deletes tracks, playlists, regions,
  markers, buses, sends, inserts, sessions or files, overwrites on bounce, export
  or save-as, closes or discards unsaved work, or rewrites audio (`sample.*`).
- The engine decides destructiveness by the command id (see below), never by a
  flag the caller or the tool supplies.

## Profiles (ADR-0341)

`AgentProfile { Careful = 0, Full = 1 }` in `agent_control.h`.

- Since protocol 125 (ADR-0380) a begin that names no profile on the wire
  requests Full; Careful is written as `profile\tcareful`. In C++
  `AgentBegin.profile` still defaults to Careful, so callers that name none
  keep their meaning.
- The engine admits Full when its own record for the launch grants it. The
  record sits beside the per-launch token it issued (`SONORA_AGENT_TOKEN`) and
  grants Full unless the launch set `SONORA_AGENT_GRANT=careful`. The wire
  carries no grant: a Full request the record does not grant is refused
  `kAgentPolicy`, and the server begins again as Careful.
- The fake's `Config::full_allowed` stands for that record and defaults to true.

Policy functions (`agent_policy.h`) take the profile:
`check_agent_op(profile, op, tool)`, `check_agent_value(profile, limit, value)`,
`check_agent_budget(profile, usage, ...)`, `agent_budget(profile)`,
`check_agent_command(profile, mode, tool, command, recording)`.

| | Careful | Full |
|---|---|---|
| Ops | `kAgentAllowedOps` (ADR-0338 verbatim); `kAgentForbiddenOps` means "refused in Careful" | every op not in `kAgentNeverOps` |
| Value limits | `kAgentRanges` (faders -60..+6, master -6..0, fader change 12 dB per strip per job, and the rest of the ADR-0338 table) | none; model validation still refuses at apply; non-finite values refused |
| Budget | 256 ops, 200 calls, 30 renders, 1200 s, 20 calls/s (ADR-0338) | 4096 ops, 5000 calls, 200 renders, 4 h (ADR-0341) |
| `agent.command` | refused `kAgentPolicy` | runs, subject to the rules below |

`kAgentNeverOps` (refused in every profile): `AddMidiSource`, `PlaceMidiRegion`,
`EditMidi`, `SetMidiRouting`, `Compound`, `RecordTake`, `RecordLoopTake`,
`AddSource`. The last three are made only by a real recording or import: the
engine mints `AddSource` itself for `source.import_file` from the copy it
wrote; an `agent.apply` that carries one is still refused.

Every commit reply lists, under `removed`, each staged member that deletes
something (`kAgentRemovingOps`), with the track or bus name, so the summary
names everything the job's one undo step takes back.

4096 ops exceed `kMaxCompoundMembers` (256). R-3 result (E1): History cannot
group several compounds as one undo, so a Full job is capped at 256 operations
per commit and a larger change is committed in parts, one undo each. A Full job
is therefore not always one undo step.

## `agent.command` (protocol 111)

`{session, tool, command, argument, reason}` in; `{seq, message}` out. The engine
runs the key router's handler for the catalogue id, audits the call and answers
with `AgentVerdict::Ran` (5). It acts at once and is not part of the undo step.

Checks, in order (`check_agent_command`):

1. Careful: refused `kAgentPolicy`.
2. `kAgentNeverCommands` in any profile: `app.quit`. The device and rate
   commands (`engine.rate.switch`, `audio.device.*`, `audio.output.select`, `devices.*`) left the
   list with ADR-0380: Full runs them, and step 4 refuses them while recording.
3. The tool/command pair must be mapped: a generated tool is the catalogue id
   itself; any other pair must be a row of `kAgentCommandTools`
   (currently `session.save`->`app.save`, `session.save_as`->`app.save_as`,
   `bounce.mix`->`mix.bounce`, `session.import`->`session.import_audio`,
   `source.import_file`->`session.import_audio`,
   `sync.tracks`->`edit.sync_tracks`, `render.subset` and `render.solo`->
   `mix.render_subset`); `ui.command` runs any
   `kAgentUiCommands` id. `latency.report` is the catalogue id itself (a
   read of the engine's state block, no document change; `READS.md`).
   Otherwise `kAgentPolicy`.
4. While recording: only `transport.stop` (`kAgentStopCommand`) runs; anything
   else refuses `kAgentRecording`.
5. Review mode and a command in `kAgentDestructiveCommands` refuse
   `kAgentDestructive`. The list: `track.delete`, `vca.delete`,
   `track.playlist_delete_unused`, `track.commit`, `edit.cut`, `edit.clear`,
   `edit.delete_time`, `clip.gain_line_clear`, `mix.bounce`, `mix.stems`,
   `app.save_as`, `app.save_copy_in`, `app.save_as_template`,
   `app.new_from_template`. Append-only within `ssp/1`.

ADR-0380 narrows step 5 with `agent_command_held(tool, command, overwrites)`:

- A `kAgentStagedCommands` pair is not run and not held: the engine builds its
  operations and stages them in the job, so the commit's one undo step takes
  it back. `source.import_file`->`session.import_audio`, and the document
  commands of slice E2 (see "Staged commands" below).
- A `kAgentHeldFileActs` act is held only when no undo can take it back:
  `session.trash.purge` always; `mix.bounce`, `mix.stems`, `app.save_as`,
  `app.save_copy_in`, `app.save_as_template` only when their target file
  exists. The engine reads the target, never the agent's word: a bounce and
  stems always take a free name, so they run at once.
- Any other destructive command is still held: `track.commit`,
  `edit.strip_silence`, `session.unused.remove`, `session.trash.restore`,
  `edit.remove_unused_tracks`.

A held command waits for the operator's `agent.approve` or `agent.reject`; the
agent's own client is refused `kAgentOperatorOnly` for both.

### Undo and save (ADR-0380 item 9)

- `edit.undo` and `edit.redo` step over this agent's own last commit, and only
  while nothing is staged and nobody edited the session since. Fader, pan,
  mute, send and plug-in parameter changes make no undo step. Anything else is
  refused `kAgentPolicy` with the reason.
- `session.save`, `app.save_as`, `app.save_copy_in` and
  `app.save_as_template` are refused `kAgentPolicy` while the job has staged
  changes: they are not in the session until `agent.commit`. Commit, begin
  again, then save. One that writes over an existing file is held for the
  operator as always, and its held line says how many staged changes it
  leaves out.

### Staged commands (ADR-0380 E2)

The engine has no selection, so a staged command names what it acts on: the
generated tool's `target` (a CommandTarget::Track id), or key=value words in
its `argument`. `name=` takes the rest of the line, so it comes last; an id is
the opaque form the reads issue (`trk:12`, `rgn:5`, `vca:3`, `fld:4`,
`grp:7`) or the bare number. A bare argument without `=` is the interface's
own (`"Lead Vox"` for `track.rename`, `"3"` for `track.colour`, `"-3"` for
`clip.gain`, `"0"` for `automation.clear_lane`).

| Ids | Targets | Operations staged |
|---|---|---|
| `track.new` | `count=` (1-64) `channels=` (1, 2) `name=` | AddTrack each |
| `track.delete`, `track.duplicate`, `track.colour`, strip toggles (`track.hpf.toggle`, `track.lpf.toggle`, `track.toggle_record_safe`, `track.toggle_track_punch`, `track.step_automation_mode`) | `target` or `tracks=` (`colour=` 1-16) | RemoveTrack, DuplicateTrack, SetTrackColour, SetMix |
| `track.trim`, `track.hpf.set`, `track.lpf.set`, `track.polarity.toggle` | `target` or `tracks=` (`db=` -24 to 24; `hz=`, which also puts the filter in; a bare number is either) | SetMix |
| `track.move_up`, `track.move_down`, `track.rename` | `target` (`name=`) | ReorderTracks, SetTrackName |
| `track.playlist_new`, `_duplicate`, `_choose`, `_rename`, `_delete_unused` | `target` (`name=`) | AddPlaylist / DuplicatePlaylist + SetActivePlaylist, SetPlaylistName, RemovePlaylist |
| `vca.new`, `folder.new`, `group.new` | `tracks=` `name=` | SetVca, SetFolder, SetGroup |
| `vca.delete`, `folder.dissolve`, `group.dissolve`, `group.toggle_suspend` | `vca=`/`name=`, `target`/`folder=`, `target`/`group=` | RemoveVca, RemoveFolder, RemoveGroup, SetGroup |
| `marker.add` | `at=` `length=` `name=` | AddMarker |
| `region.rename`, `region.colour`, `clip.gain_line_clear`, `clip.group`, `clip.ungroup`, `edit.fades_remove` | `regions=` (`name=`, `colour=` 1-16 or `track`) | SetRegionName, SetRegionColour, SetRegionGain, SetClipGroup, SetFade |
| `clip.gain`, `clip.gain_up`, `clip.gain_down` | `regions=` `db=`, or `tracks=` `from=` `to=` `db=` | SetRegionGain (the range planner on a range) |
| `edit.clear`, `edit.cut` | `tracks=` `from=` `to=` | SplitRegion at the edges, RemoveRegion |
| `edit.delete_time`, `edit.insert_time` | `tracks=` `from=` `to=` | as clear, then ShiftRegions (regions only: automation and markers stay) |
| `edit.separate_at_selection`, `edit.trim_start_to_insertion`, `edit.trim_end_to_insertion`, `edit.fade_to_start`, `edit.fade_to_end` | `tracks=` `at=` (separate: or `from=` `to=`) | SplitRegion, TrimRegion, SetFade |
| `automation.clear_lane`, `automation.clear_track` | `target` (`param=` volume, pan, mute; `from=` `to=`) | EditAutomation with no points |
| `automation.dip`, `automation.dip.repeat` | `tracks=` `from=` `to=` `db=` `ramp_in=` `ramp_out=` | the Automation Dip planner's EditAutomation |

`edit.cut` stages the same removal as `edit.clear`: the agent has no
clipboard. A command whose targets change nothing is refused
("finds nothing to change"); one that would stage more than 256 operations
is refused whole. The commit reply lists every RemoveTrack, RemoveInsert,
RemoveSend, RemoveBus, RemoveRegion, RemovePlaylist, RemoveMarker, RemoveVca,
RemoveFolder and RemoveGroup under `removed`.

Not staged yet, so the engine answers NotImplemented: `edit.copy`,
`edit.paste`, `edit.duplicate`, `edit.repeat`, `edit.spot`,
`edit.heal_separation`, `edit.trim_to_selection`, `edit.insert_silence`,
`clip.toggle_mute`, `edit.fades`, `edit.fade_selection`,
`clip.gain_point`, `clip.gain_point_remove`, `clip.loop`, `clip.unloop`,
`comp.new`, `comp.copy_to_main`, `track.combine_stereo`, `track.split_mono`,
`automation.snapshot`, `automation.thin`, `automation.write_selection`,
`edit.copy_range_*`, `edit.move_range_*`, `tempo.undo`, `tempo.redo`. The
engine's own commands (`track.freeze`, `track.commit`, the `sample.*` edits,
`clip.gain_render`, `edit.consolidate`, `tempo.edit`, arming) run at once
as before.

### `ui.command` and `sync.tracks` (ADR-0380 U2, protocol 126)

`ui.command {command, target?, argument?, reason}` runs a view, window, tool
or insert-cursor id (`kAgentUiCommands`: zoom, edit modes, tools, track
heights, windows, `slot.*`, `plugin.editor.*`) on the interface. The
selection ids (`track.select*`, `edit.select_all`), the lane zooms and
`session.remove_unused_audio` keep their generated tools and are relayed the
same way. The engine posts `EventKind::InterfaceCommand`
(`api/agent_ui_relay.h`); every attached interface runs the id as its key
would. Nothing is staged and no undo step is made; with no interface
attached nothing happens. `sync.tracks {reason}` opens Sync Tracks: its
planner and its Apply (one `SetPlaylistRegions`) stay the operator's.

### `source.import_file` (ADR-0380 §4)

`{path, track?, at?, name?, reason}`: an absolute path to a WAV, BWF, RF64 or
MP3 file (ADR-0378) of at most 4 GB (`kAgentImportMaxBytes`). The engine copies
it into the session's `Audio Files/` under a free name on the control thread,
never on the audio or disk-writer thread, and stages `AddSource`, `AddTrack`
(no `track` given) and `PlaceRegion` at `at` in the job. On an existing audio
track of the same channel count the PlaceRegion may cover audio, so the commit
waits for review (ADR-0348). The argument on the wire is
`api/agent_import_file.h`'s. A refused import after the copy leaves the copy
unused in the pool folder; nothing is unlinked.

### Insert tools by URI

`insert.add {strip, uri, slot, name?, params?}` and
`insert.replace {insert, uri, name?, params?}` name the plug-in by the URI the
catalogue and the session read give it: an LV2 URI, or `vst3:` and the class
id's 32 hex digits. `insert.add` refuses an occupied slot (use
`insert.replace` or `insert.move`). `insert.state {insert, state?}` gives an
insert another insert's saved state of the same plug-in, or its defaults.

### Typed transport tools (`x-ssp-kind: "transport"`)

The transport commands that take an argument have hand-written schemas with
typed fields instead of the generated `argument` string, so the model gives
numbers and gets a refusal naming the field (`invalid-arguments`) before the
engine is asked:

| Tool | Fields | Argument sent |
|---|---|---|
| `transport.locate` | `frame` | `48000` |
| `transport.set_pre_roll`, `transport.set_post_roll` | `frames` | `96000` |
| `transport.play`, `toggle_play`, `toggle_loop`, `toggle_loop_record`, `toggle_cycle` | `from`, `to`, both or neither | `""` or `A-B` |
| `transport.cycle_selection`, `transport.punch_selection` | `from`, `to` | `A-B` |
| `transport.varispeed` | `ratio`, 0.5 to 2.0, at most six decimals | `1.25` |

Frames are integers from 0 to 2^48 (`kMaxLocateFrame`), `from` before `to`;
the server checks them with the contract's parsers (`parse_locate_frame`,
`parse_play_range`, `parse_varispeed`), so it refuses exactly what the
engine would. Nothing is rounded or clamped. The record tools (`transport.record`,
`record_ready`, `toggle_record`, `punch`, `stop`) take no argument and stay
generated. No tool records a take any other way: `RecordTake`,
`RecordLoopTake` and `AddSource` are `kAgentNeverOps`.

## Refusal words

The first words of a `Failed` reply's text (`agent_control.h`):

| Constant | Text | Meaning |
|---|---|---|
| `kAgentStale` | `agent: session changed, read it again` | rebase once failed |
| `kAgentRecording` | `agent: recording, held until transport stops` | recording hold |
| `kAgentPolicy` | `agent: refused by policy` | profile or allow-list refusal |
| `kAgentBudget` | `agent: job budget spent` | budget exhausted |
| `kAgentToken` | `agent: no agent rights` | missing or wrong token |
| `kAgentBusy` | `agent: another agent session is open` | one session at a time |
| `kAgentNoSession` | `agent: no such agent session` | unknown session |
| `kAgentAwaitingReview` | `agent: waiting for the operator's review` | Review job waiting |
| `kAgentOperatorOnly` | `agent: only the operator approves or rejects` | `agent.approve`/`reject` from a tool |
| `kAgentUnmeasured` | `agent: measure after the last change before commit` | commit before measure |
| `kAgentDestructive` | `agent: destructive, needs approval in review mode` | held for the operator's approve or reject (ADR-0380: irreversible file acts and not-yet-staged deletions) |

Refusals name the range or the field where they can (refuse, never clamp).

## Coverage

`docs/protocol/ssp/v1/coverage.json`, schema `coverage.schema.json`: sorted by
`id`, each row either `{"id", "source", "tool"}` or
`{"id", "source", "excluded", "why"}`. `source` is `op` (model op kind), `command`
(catalogue id) or `guard` (a name listed so it cannot arrive unlisted).

Reason classes: `out_of_scope_midi`, `out_of_scope_owner` (video, surround,
binaural, AAF export), `view_only` (`tool.*`, `zoom.*`, `edit.mode.*`, `focus.*`,
`window.*`, track height and visibility, `marker.recall`, cursor moves),
`system` (`app.quit`, `engine.rate.switch`, `audio.device.*`, `audio.output.select`,
`devices.set_master`, `plugin.editor.open/close`, `plugin.graph.*`),
`engine_only` (`RecordTake`, `RecordLoopTake`, `AddSource`, `Compound`).

The seeded table (38 rows, `complete: false`) holds the mix ops and the
exclusions the policy names. [pending] COV enumerates `command_catalog()`, the
op kinds of `model/op_codec.h` and the agent wire requests at run time and
sets `complete: true`. Then `agent_tools_coverage_test` fails when an entry is
in neither column, when a listed tool has no schema with a valid and an invalid
example, or when the table names an id that no longer exists.

## Adding a tool

1. Pick the catalogue id or op kind it exposes. If it is a composite, add a row
   to `kAgentCommandTools` (or the op expansion in the server) in the same PR.
2. Write `docs/protocol/ssp/v1/<id>.schema.json` (2020-12) with `x-ssp-kind`,
   `annotations`, `x-ssp-op` for writes, and `x-ssp-limit` for limited fields.
3. Add `<id>.valid.json` and `<id>.invalid.json` in `v1/examples/`. Write tools
   with a range also carry an `out_of_range` example.
4. Set the row in `coverage.json` to `tool` (or an `excluded` reason with a why).
5. Keep the destructive flag true for any tool whose command is in
   `kAgentDestructiveCommands`.

Do not reuse a removed id, and do not change the meaning of a field within
`ssp/1`: changing it bumps the major.

## Token

- The launch token grants the Full profile (ADR-0380). The engine launch
  variable `SONORA_AGENT_GRANT=careful`, set beside the token, limits the
  launch to Careful; the wire never carries it.
- Environment variable `SONORA_AGENT_TOKEN` (`kAgentTokenEnv`), at least 32 bytes
  (`kAgentTokenMinBytes`). `agent.begin` without it is refused.
- Issued per launch by the engine, which also records whether the launch grants
  Full. The token is not stored in the repository or in a config committed
  anywhere. [pending] U1 decides how the operator obtains the launch token for a
  manual `claude -p` run.

## Engine wire (protocol 111)

- Capability `agent.control`.
- Commands: `agent.begin`, `agent.read`, `agent.apply`, `agent.diff`,
  `agent.measure`, `agent.note`, `agent.commit`, `agent.rollback`, the operator's
  `agent.approve` and `agent.reject`, and `agent.command` (111).
- `agent.choice` (ADR-0380 item 9, `api/agent_operator.h`): the operator's
  choice of mode and profile ceiling for the next jobs. The server only asks
  it, after a begin, to answer the mode the job really runs in.
- Events: `AgentAudit` (17), `AgentState` (18).
- Hello: a peer of 110 is refused at Hello, so it never sees `agent.command` or
  `profile = full`. Protocol 109 and older are refused the same way.
- `AgentVerdict::Ran` (5) is the 111 verdict; a 110 decoder refuses it by range.
- Sources: `contracts/api/include/sonora/api/agent_control.h` (commands, profile,
  refusal words), `messages.h` (history of protocol numbers, the Hello gate),
  `agent_policy.h` (tables and checks), `agent_control_wire.cpp`, `agent_policy.cpp`.

## Placeholders

Examples and fixtures use placeholders such as `<your-launch-token-here>`. A real
token never goes into `docs/`, a test fixture, a log line or a PR.

## Acceptance checks

These are the owner-run checks of the full feature (plan section 14.6). They run
on the owner's machine with his own logged-in `claude`.

- **AP-6.** `claude -p --mcp-config <sonora.json> "list what you can do"`.
  Pass: the `system/init` message lists every tool of `coverage.json` as
  `mcp__sonora__*`, and the count is logged.
- **AP-7.** `claude -p --mcp-config <sonora.json> "record 8 bars on track 3, then comp the best take"`.
  Pass: the take is recorded and intact, and the comp is one undo step.
- **AP-8.** `claude -p --mcp-config <sonora.json> "bounce the mix to a WAV and save the session as v2"`.
  Pass: the WAV file is present; the session is saved as v2; in Review mode,
  nothing is overwritten without approval (the bounce and the save-as wait for
  the operator).

The amendment is accepted when `agent_tools_coverage_test` is green, every tool
has a schema with a valid and an invalid example, one conformance test per area
(transport, edit, mix, tracks, automation, session) is green against the fake
engine in `--jsonl` and MCP mode, and `api_agent_policy_profile_test` is green.
The coordinator records AP-6 to AP-8 in `planning/FINAL-ACCEPTANCE.md`.

## Open questions

- R-1: that Claude accepts dotted names is unverified; the server maps `.` to `_`
  either way.
- R-2: the token cost of a full tool list in `system/init` is unmeasured. If it is
  too large, an `ssp://tools/<area>` discovery resource is added (ADR-0341
  amendment).
- R-3 (answered by E1): History cannot group several commits as one undo; a Full job is capped at 256 operations per commit, one undo each.
- How the manual launch token is shown to the operator (U1).
- Whether `sonora-agent-tools` is on `PATH` in the image (T1-B and packaging).
- The exact text the server prints when the engine is older than protocol 111
  (T1-B).
