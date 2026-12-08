# ADR-0358 — Remove unused audio: a reference set built from every session file, moved to a session trash, permanent delete separate

- Status: **Proposed**, 2026-12-07 (accepted with its code, plan
  `planning/plans/session-remove-unused-audio.md`).
- Proposed by: architect, from the owner's request (2026-12-07): "an option
  to remove all the tracks that are not used".
- Builds on: ADR-0018 (the session folder owns its media; orphan offer §6),
  ADR-0303 (restore from autosave).

## Summary

- §1: "unused" is computed by the engine on the control thread as the
  complement of a **reference set**, never as "not on the timeline".
- §2: the reference set is the union of every reader that could bring a
  file back: all playlists/comps of every track (muted, hidden, inactive,
  frozen included), the clip list, undo/redo history, every `.sonora`
  file in the folder (autosaves, backups, versions, templates), freeze and
  analysis sidecars of referenced sources, the open take and the
  recovery/orphan candidates.
- §3: two steps on the wire: `ScanUnusedMedia` returns a preview (files,
  sizes, reason) with a token; `RemoveUnusedMedia{token, mode}` acts only
  on that list, re-validated. Refused while recording or while a save or
  cleanup is pending.
- §4: default mode **Move to session trash** (`<session>/Trash/<date>/`,
  same filesystem, `rename` + folder `fsync`, a manifest for restore).
  **Delete permanently** is a separate mode: it only empties the session
  trash, behind its own confirmation. No system (freedesktop) trash.
- §5: empty/unused *tracks* are a separate, UI-only command over the
  existing undoable track delete; it never touches files.
- §6: protocol bump (next free at landing, tentatively 121); session format
  unchanged (the trash is outside the document).

## Context

Recording sessions accumulate takes no track plays: discarded passes,
loop-record layers, undone recordings. On a USB stick the space is scarce.
Nothing on main removes them: the save cleanup (`session_saver`) only
prunes our own superseded state files, and the orphan offer (ADR-0018 §6)
finds takes to *place*, not to remove. Losing a take is the worst outcome
in the product, so the dangerous part is the definition of "unused": a
file the visible timeline does not play may still be referenced by an
alternate playlist, a comp lane, the undo history, an autosave the user
may restore (ADR-0303) or another session file sharing the folder.

## Decision

### 1. The engine decides, from the reference set

The interface never computes unused files: it sees only the model it is
sent. The engine's control thread builds the reference set from the model
and the folder. Nothing runs on the audio thread; the scan is file-system
work and lives on the control/disk worker that `find_orphan_takes()` uses.

### 2. What counts as used (any one suffices)

1. Any clip in any playlist of any track, active or alternate, any comp
   lane or take lane, whatever the track's mute, hide, inactive or
   frozen state.
2. Any entry of the clip list / audio files list (including clips the user
   left there from the orphan offer).
3. Any source named by an operation in the undo **and** redo history.
4. Any source named by **any** `.sonora` file under the session folder,
   parsed: the main file, `Session File Backups/` autosaves, Save-As
   versions left in place, templates. A file that fails to parse makes
   the scan **refuse** (it names the file), never treat its media as unused.
5. Freeze/render, waveform/peak, elastic/beat/transient analysis sidecars
   follow their source: kept if the source is kept. A sidecar whose
   source is gone is removable (cache, rebuildable) and reported as such.
6. The take being written, any take in close, and every crash-recovery or
   orphan-offer candidate not yet answered.
7. Plugin state files: out of scope (the save cleanup owns them).
8. Files outside the session's `Audio Files/` (and `Rendered/`) folders
   are never candidates; files under `Trash/` are not rescanned.

### 3. Preview, token, re-validation

`ScanUnusedMedia` replies with `{token, entries:[{path, bytes, kind
(take|import|render|sidecar), last_modified}], total_bytes}`. The token
binds the model revision and the folder listing. `RemoveUnusedMedia{token,
mode, paths}` (paths: a subset the user kept ticked) is refused with a
stale-token error if the model changed, a take started, or any listed file
changed; the client rescans. Refused outright while recording, during a
close, or with a deferred save cleanup pending.

Refused as `busy` too while a writer outside the engine has files in
"Audio Files/" that no source names yet: Import Session Data, a paste from
another session, Import Audio (drag-and-drop, the loop browser, Vocal Glue's
harmonies) and Split to Stems copy file by file from the interface's
process and apply their AddSources only after the last. Each holds an OS
advisory lock (`platform::FolderLock`) on its own folder under
`<session>/.sonora-writers/` from before its first file until its sources
are applied or its files deleted (`session_files/session_writers.h`). The
engine takes the lock on `.sonora-writers/` itself for the whole scan,
remove or restore, then looks for a held writer; a writer takes its own
lock first, then looks for the engine's, and backs off with a held notice
if it is there. A writer that dies releases its lock with the process, and
its empty folder counts for nothing. No contract change. Where the platform
has no file lock (the neutral build) nothing is excluded, as for the
engine's own folder lock. Purge unlinks only the files its manifest lists;
anything else in a batch folder stays, the batch stays listed, and the
refusal names the first such file (review of PR 1260, 2026-12-07).

### 4. Trash, not delete

Mode `move` (default): `rename` into `<session>/Trash/<yyyy-mm-dd-hhmm>/`
keeping the relative path, write `manifest.json` (original path, size,
hash of the first 64 KiB), `fsync` both folders. Same filesystem, so it is
atomic and costs no space until emptied. `RestoreTrash{batch}` moves back.
Mode `purge`: unlink the content of `Trash/` (all batches or one), with its
own confirmation in the UI. Save As never copies `Trash/`.

### 5. Unused tracks

"Remove unused tracks" selects tracks with no clip in any playlist, no
input armed, no sends/returns feeding others and no automation, and
deletes them with the existing undoable track-delete operation. No disk
effect.

The confirmation lists every candidate with a tick. A track with any
insert, or with its input monitored (monitor mode Input), is listed
unticked: it may be a live input path set up and not yet recorded on, so
Return alone never removes it; the operator ticks it to include it
(review of PR 1260, 2026-12-07).

## Rationale

The cost we avoid later is a lost take, which no feature pays back. A
reference set that is too wide costs only some disk space; one that is too
narrow loses audio. Refusing on an unparsable session file fails loudly
instead of guessing. A session-local trash on the same filesystem is
atomic, survives a reboot of a live USB (system trash in a tmpfs home
would not) and is restorable from the session itself.

## Consequences

- Protocol bump; new control commands; `Trash/` becomes a known folder
  (ignored by orphan scan, Save As, gather).
- Disk space is reclaimed only on purge; the dialog says so.
- Scanning parses every `.sonora` in the folder: cost on a large folder is
  unmeasured (see Unverified).

## Alternatives rejected

- **Timeline-only "unused"** (what most DAWs' first pass does): drops
  alternate playlists and undo; loses takes.
- **Direct delete as default**: irreversible on the first wrong click.
- **System trash (freedesktop)**: on the live image `$HOME` may be tmpfs
  or another filesystem; a cross-volume move is a copy, slow and not
  atomic, and is lost on reboot.
- **Interface computes the list**: it lacks the folder's other session
  files and the recording state; two sources of truth.

## Unverified

1. Scan time of parsing every `.sonora` plus stat of every file on a
   large session on a USB stick (researcher: 500 takes, 30 autosaves,
   USB 2 and 3 stick; must stay under 2 s or move off the control thread
   with progress events, like `find_orphan_takes()`).
2. That `rename` on the image's exFAT/ext4 data partition is atomic with
   the folder `fsync` (researcher: power-cut test on the stick).

## Update, 2026-12-07: the contract as landed (slice A, protocol 121)

`contracts/api/include/sonora/api/unused_media.h` (the header is the
normative text), capability `session.unused_media`, six engine commands:
`session.unused.scan`, `session.unused.page`, `session.unused.remove`,
`session.trash.list`, `session.trash.restore`, `session.trash.purge`; and
three interface commands for slice D: `session.remove_unused_audio`,
`window.session_trash`, `edit.remove_unused_tracks`.

1. **No delete mode on remove.** The plan's `mode move|purge` is dropped:
   remove always moves, and only purge unlinks (§4).
2. **Bounded on the wire.** Every argument and reply fits `wire::kMaxText`
   (64 KiB). The report (up to 10000 entries, 4 KiB paths) is read in pages:
   scan answers page 0, `session.unused.page{token, from}` the rest. A
   remove names entries by index ranges into the token's report
   (`ranges=0,2-4`), so ticking every other one of 10000 files is ~25 KiB.
   Past 10000 unused files the report counts the rest in `more`; a file
   whose name cannot go on the wire counts in `unlisted` and is never a
   candidate, so one odd name does not cost the report. The trash holds 256
   batches; the next remove is refused `trash_full`. Nothing is dropped
   silently.
3. **Purge is bound to what the operator confirmed.** Its argument names
   the batches (at least one; no empty, no wildcard); "Empty trash" names
   every batch the list showed, so a batch made after it is kept. A name
   that does not pass `is_trash_batch_name` is refused `bad_argument`; one
   that is not in the trash refuses the whole purge.
4. **Partial failure.** `io_error` names the file at fault, the batch and
   `done`. Nothing is rolled back (a rollback is more renames that can fail
   alike): a remove's moved files stay in the named batch, whose manifest
   lists exactly them; a restore's restored files are back, the rest stay;
   a purge's unlinked files are gone, the rest stay.
5. Remove answers the batch it made (`unused.removed`: name, files, bytes);
   the batch is named `yyyy-mm-dd-hhmm` local time, `-2`, `-3` when taken,
   and the list carries its creation time.
6. A refused scan answers Ok with a page whose `refusal` is set; the
   others answer Failed with an `unused.refusal` text (`stale_token`,
   `recording`, `busy`, `unparsable_session`, `bad_argument`,
   `no_such_batch`, `restore_conflict`, `trash_full`, `io_error`), which the
   interface holds as a notice. A token is spent by one remove.
7. Agent policy: the commands are excluded from ssp tools; remove, restore,
   purge and `edit.remove_unused_tracks` are in `kAgentDestructiveCommands`.

FakeEngine answers all six from `Config::unused_media`
(`fake_engine_unused_media.cpp`) and scripts busy, an unparsable session
file, an I/O failure at a path, and a file appearing (restore conflict).

## Amendment, 2026-12-08: the original of a tuned copy (ADR-0360 section 6)

Section 2 gains a ninth rule, asked by ADR-0360 and landed with the vocal
pitch editor's sidecar (engine/control/src/unused_media_scan.cpp,
`keep_tune_originals`):

9. A source named as `original.path` by the `.tune.json` sidecar of a used
   source is used; the rule repeats until no copy adds an original, so a
   chain of copies keeps the take it came from. A sidecar that does not
   parse, or whose `original.path` is absolute or steps out of the session
   folder with `..`, makes the scan **refuse**, naming it, as rule 4 does
   for a `.sonora` file: the take it names is unknown, so nothing may be
   called unused. The sidecar of a used copy follows its copy (rule 5); the
   sidecar of an unused copy is removable with it.

Without this rule the take becomes unreferenced once the undo history no
longer names it, and Remove Unused Audio would move the only clean copy of
the vocal to the trash. Tests: `pitch_unused_media_tune`.
