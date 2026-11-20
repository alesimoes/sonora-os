# ADR-0301: A missing source plays silence for its clips; the session says which

- Status: Accepted (contract, slice S1; engine, slice S2). The UI slice
  (S3) follows it.
- Date: 2026-11-20
- Plan: `planning/plans/engine.missing_source_plays_silence.md`
- Composes with: ADR-0009 (undo covers the edit, not the pool), ADR-0018
  (the session folder owns its media), ADR-0123 (AAF/OMF import refuses
  missing media at import)

## Summary

- One audio file the engine cannot open (deleted, unreadable, not a WAV)
  must not stop playback. Its clips play silence; every other clip, track,
  bus and plug-in plays as edited.
- Silence is a property of the **plan**: the plan builder emits no segment
  for a clip whose source is missing, so the audio thread sees a plan with a
  hole and gains no new code path. Nothing branches on an error in the
  callback.
- The engine reports a **standing set**: `EventKind::MissingMedia` (16),
  `api/missing_media.h`, one line per source (id, clip count, the reader's
  reason, the path as stored). Replaced whole when the set changes, empty
  clears, replayed to a client that attaches later.
- A missing file is retried at every plan build, so a file copied back by
  hand plays at the next edit and leaves the set.
- **Relink** is a model operation, `RelinkSource{source, path}`
  (`sonora/model/relink_source.h`), in the pool's family (SessionOp).
- Protocol 104 (reserved by the coordinator; 103 is another branch's). No
  state layout, session or window format change: a Source already carries
  its path.

## Contract

- Event text: `"<source_id>\t<clips>\t<reason>\t<path>\n"` per source,
  ascending ids, each once, the path last so a tab in it cannot shift a
  field. `frame` is the total missing; the list stops short of it only when
  the text would pass `wire::kMaxText` (64 KiB). flags 0. The wire decoder
  refuses an id of 0, ids out of order or twice, an empty or absolute path,
  a control byte, a field past its limit (path 4096, reason 512 bytes), a
  `frame` smaller than the list.
- `RelinkSource` rewrites one audio source's path. The path is checked as
  AddSource checks it (relative, '/'-separated, inside the folder) and must
  not be another source's. The same path again is accepted and changes
  nothing. The engine copies a file chosen outside the session folder into
  it first (ADR-0018) and refuses a relink while a take records, with
  `missing_media_relink_recording()`.
- Fake engine: `set_missing(MissingMedia)` posts the set and replays it on
  attach; `relink_log()` records every applied RelinkSource; the recording
  refusal is the engine's.

## Decision on undo (deviation from the plan, recorded)

The plan asked for RelinkSource as "self-inverse, one undo step". The pool
is outside edit undo (ADR-0009: `History::undo()` restores the `EditState`
only, so undoing a take never loses its audio). Making a pool edit undoable
would change History for every operation. So RelinkSource is **not
edit-undoable**, as AddSource is not, and it is its own inverse: the
interface's Undo of a Locate sends RelinkSource with the previous path,
which the engine applies like any other. The UI slice owns that step; QA's
"Undo returns to silent" holds through it.

## Engine (slice S2, as built)

- `PlaybackController::registered()` answers `SlotOutcome::Ready`,
  `Missing` (reason: "not found", "not readable", or the WAV reader's own
  words) or `Refused` (the full source table, still a refusal of the plan).
  A file is retried at every build; a file registered earlier and deleted
  since is Missing too, since its chunks could never become resident and a
  roll would wait on them for good.
- `build_plan()` leaves a region out as it leaves out a muted one when any
  of its channels' sources is Missing; a crossfade partner keeps the
  crossfade's extent and shape and plays its half alone.
  `PlanReport::missing` lists each source once (clips, tracks).
- The server sends `MissingMedia` when the report's set changes
  (`engine_control_server_missing.cpp`).
- A RelinkSource with an absolute path is rewritten before it is applied:
  inside the folder, relative; outside, copied durably into
  `Audio Files/` (a free name), and relinked to the copy. Refused while a
  take records or closes, before any copy.
- `mix.bounce` (every format, lossy too) and `mix.stems` refuse while a
  region their range and audible tracks reach has a source that does not
  open, naming each file (`missing_source::render_refusal`).
- Runtime loss: a file deleted under a playing plan fails its reads
  (`DiskReader::read_errors()`), its chunk slots stay unlinked and the
  audio thread plays them as silence, counted as misses; the next build
  leaves its clips out. Nothing was added under `Session::process()`.

## Alternatives rejected

- (a) Status quo, refuse the plan: one lost file stops every edit from being
  heard.
- (b) Silence from the audio callback on a read error: the RT path would
  branch on an error and the plan would still claim the audio is there.
- (c) Refuse the session at Load: the owner could not open a session to
  repair it.
- (d) Drop the clips from the document: destroys the user's edit.

## Consequences

- Bounce, export and stems refuse while a clip they render is silent,
  naming the files (S2); recording is never refused for it.
- An older peer (102 or lower) is refused at Hello, so it never meets the
  new event kind or operation mid-session.
