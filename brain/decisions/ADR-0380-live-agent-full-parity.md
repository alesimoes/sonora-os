# ADR-0380: live agent with full parity from the first call

- Status: Proposed (draft, travels with the contract PR of plan `live-agent-full-mix`)
- Date: 2026-12-15
- Amends: ADR-0341 (§1 where Full is granted, §5 destructive hold), ADR-0348 (import), ADR-0379 amendment (AddSource paired with PlaceRegion)

## Summary

An agent holding the launch token (`SONORA_AGENT_TOKEN`) connected to an
already-open Sonora runs the Full profile from its first call, with no window
or approval (owner, 2026-12-15). Full means parity with the interface and
sonora-ctl: every catalogue id, op and wire request in `coverage.json`, minus
carriers, the owner's own commands, `app.quit`, forged takes and features
Sonora does not have (MIDI, AAF, surround, binaural, video). What stays is not
a permission gate: token authentication, the audit of every command, the
ADR-0341 Full budget, one undo step per commit with deletions listed in the
commit summary, the recording hold, and a per-act approval only for the few
file acts undo cannot reverse.

## Context

Mixing live through the installed tool server hit: no `insert.add` planner;
Careful refuses every `agent.command` (`track.delete`, bounce); Full only when
the engine's launch record grants it, so the owner had to relaunch;
`region.gain` refused in Careful; `session.import_audio` needs a UI browser
and is held; catalogue commands run outside the job's undo step. The owner
first asked for an in-app grant, then decided against any consent mechanism.

## Decision

1. **Full by default**: the engine's launch record grants Full to the token
   it issues (`AgentGrant.full = true`); `AgentBegin` without a profile and
   the tool server's default request Full. Careful stays selectable by the
   client. No other client without the token gets agent rights (unchanged).
2. **Undo**: every document-editing catalogue command is translated to model
   ops and staged in the job's Compound (pattern of
   `agent_track_commands.h`), never run through the key router. Destructive
   ops commit without a per-act hold and are listed under "Removed" in the
   commit summary. Supersedes ADR-0341 §5 for undoable edits.
3. **Held file acts** (`kAgentHeldFileActs`): `session.trash.purge`, and a
   save-as / bounce / stems that would overwrite an existing file, stay held
   for the existing operator-only `agent.approve`/`agent.reject`. A bounce
   to a new file runs at once.
4. **Media**: `source.import_file {path, track|new_track, at, name}`: the
   engine copies/converts into the session folder off the audio thread
   (`agent_import`), mints the source and stages AddSource (+AddTrack) +
   PlaceRegion in the job. An agent-built AddSource stays refused.
5. **Audit and budget**: every call audited as today; ADR-0341 Full budget.
6. **Protocol**: one bump if the wire changes (new commands' schemas, held
   file-act flag); number reserved by the coordinator, placeholder `PROTO_TBD`
   (main is 124).

7. **Amendment, PR 2 (2026-12-15)**: the contract carries what the
   engine and the fake share. `kAgentStagedCommands` lists the
   agent.command pairs the engine stages as ops instead of running
   (`source.import_file` -> `session.import_audio`; the E2 commands join it
   as they are staged); `agent_command_held(tool, command, overwrites)` is
   the one hold rule: a destructive command is held unless staged, and a
   `kAgentHeldFileActs` act only when it writes over a file. The engine
   asks its host whether the target exists (a bounce and stems always take
   a free name, so they never do; a save-as names its file); the fake takes
   every target as existing unless `Config::fresh` names it.
   `api/agent_import_file.h` is the import's argument (path, track or new,
   at, name; a bare path still reads) and `kAgentImportMaxBytes` its 4 GiB
   cap. No protocol bump: agent.command's text carries it, a pre-125 peer
   is refused at Hello. An import placed on an existing track stages a
   PlaceRegion, which ADR-0348 still holds for review; on a new track it
   covers nothing and is not held.

8. **Amendment, PR 3 (2026-12-15): parity with the command surface.**
   - *E2*: the engine builds the document commands of
     `kAgentStagedCommands` (tracks, playlists, VCAs, folders, groups,
     markers, strip toggles, regions and clips, range edits, automation
     lanes) on the job's staged copy, one file per domain
     (`engine/control/src/agent_cmd_*.cpp`), and stages them like an
     agent.apply. The engine has no selection, so a command reads its
     targets from the tool's `target` or from key=value words in its
     argument (`tracks=trk:1,trk:2 from= to= regions= at= name=`); a bare
     argument is the interface's own. `kAgentRemovingOps` gains RemoveVca,
     RemoveFolder and RemoveGroup. Commands whose behaviour lives only in
     the interface's edit controller (copy/paste, comping, clip loop,
     snapshot/thin, range move/copy) are not staged yet and answer
     NotImplemented; they never run outside the job.
   - *U2*: view, window, tool and selection ids (`kAgentUiCommands`) are
     relayed, not staged: the engine posts `EventKind::InterfaceCommand`
     (`api/agent_ui_relay.h`) and each interface runs the id on its own
     registry, queued after the poll. They change no document state, so
     they make no undo step. The `ui.command` tool carries any of them;
     the wire decoder and the interface both refuse any other id. The
     insert-cursor ids that edit the chain (slot.remove, slot.bypass,
     slot.move_up, slot.move_down, slot.compare) are not relayed: run by
     the interface they would change the live document outside the job's
     undo step and Removed list. agent.command refuses them
     (`kAgentInterfaceDocumentCommands`); the agent stages the same edits
     by insert id through insert.remove/bypass/move/set_params. A cleared
     automation range (an EditAutomation that drops points) is listed
     under Removed.
     Protocol 126 (a pre-126 interface would drop the event as unknown).
   - *T2*: every catalogue id but the carriers, `agent.approve/reject`,
     `app.quit` and `window.step_sequencer` has a tool. The device and rate
     commands leave `kAgentNeverCommands` (plan risk "Device/rate
     commands": admitted, refused while recording). Sync Tracks stays the
     interface's planner: `sync.tracks` opens it and its Apply is the
     operator's one `SetPlaylistRegions`.
9. **Amendment 2026-12-27: the operator's side works end to end** (audit of
   the mix agent). What waits for approval is unchanged (ADR-0348 §2 and the
   held acts above); this makes it visible, answerable and settled.
   - *Standing state*: the last `AgentState` is sent again to a client that
     attaches later, and `agent.diff` adds one `held` line naming a held
     command. A window opened after the hold shows Approve; closing the
     window no longer forgets the job.
   - *Orphans*: a job whose agent left while it waited stays for the
     operator and ends once settled. `agent: another agent session is open`
     names what waits.
   - *`agent.choice`* (`api/agent_operator.h`): the operator's mode replaces
     the one a begin asks for; the operator's profile is a ceiling. Refused
     to the holder, and a client that chose is refused a begin, so the agent
     never drops its own review. Clients have no identity on the wire
     (ADR-0341), so this has the strength of the `agent.approve` gate, no
     more. No protocol bump: a new command, announced in Hello.
   - *Undo*: `edit.undo`/`edit.redo` step over the agent's own last undoable
     commit, only while the document is as that commit left it (equal
     revision) and nothing is staged. The history is the operator's.
   - *Save*: a save while changes are staged is refused with their count: the
     document does not hold them, and "saved" would be read as done. A save
     that overwrites a file is still held, never refused instead: the hold is
     the operator's, and its reason names the count it leaves out.
   - *Ids and pages*: reads issue the ids writes take (`rgn:`, `mrk:`,
     `src:`; `reg:` and `mk:` stay accepted), `sources.list` lists the
     sources, and a list resource takes `?offset=N&limit=N`.

## Rationale

The cost later: a consent step the owner does not want gets clicked
through or worked around; relaunching to change profile loses the live
session. Staging edits instead of running commands makes "one undo per
commit" an engine property, so the safety that remains is undo, not a gate.
Holding the few irreversible file acts keeps "never lose a take" where undo
cannot help.

## Consequences

Engine: command-to-op translators for every document command (largest work),
import staging, default Full. Tool server lists the whole catalogue. A
compromised token now has Full; the token stays per launch and local only.

## Alternatives rejected

- **Owner grant inside Sonora (dialog, duration, revoke)**: rejected by the
  owner, 2026-12-15.
- **Relaunch with `--profile full`**: loses the live session.
- **Per-act approval of every destructive edit** (ADR-0341 §5 as is): dozens
  of dialogs per mix; undo covers them.
- **Run commands then snapshot-diff into an undo step**: races with the
  operator's edits, hides members from the checks.

## Unverified

Import/convert time of long WAVs on USB-stick storage during playback
(researcher: time `agent_import` of a 10-min 96k stereo file during playback;
dropout counter must stay 0).
