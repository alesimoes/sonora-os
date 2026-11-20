# Plan: engine.missing_source_plays_silence - a missing source silences only its clips

Status: approved   (architect sign-off: architect, 2026-11-20)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20

## 1. Goal and user experience  (architect)
Today `PlaybackController::registered()` (engine/control/src/playback_controller.cpp:64-77)
returns false when `DiskReader::add_source()` cannot open the WAV
(disk_reader.cpp:77-91), `build_plan()` (plan_builder.cpp:238) returns false, and
`EngineControlServer::show_document()` (engine_control_server.cpp:966-972) posts
"playback: the session as edited cannot be played: ...". The old plan keeps
playing, so every edit after the fault is not heard; one lost Kick_01.wav makes
the whole session "break" (observed 2026-11-20).

Wanted:
1. A source that is missing or unreadable plays silence for ONLY the clips that
   use it. Every other clip, track, bus, plugin and edit plays as edited.
2. A persistent notice lists each missing file, where it was expected (path as
   stored, resolved against the session folder) and how many clips on which
   tracks use it. It stays until the file is back, the source is relinked, or
   the clips are removed. It is not a toast that expires.
3. Two actions per file (memory: missing media offers Skip or Stop only; here
   playback is already safe, so no Stop):
   - **Locate...**: pick the file; the source is relinked (path rewritten, one
     undoable model edit) and plays from the next plan.
   - **Skip**: keep the silence; the entry stays listed in the Notifications
     panel (held, dimmed) but its toast and badge urgency are dismissed.
   Nothing deletes a source or a clip on the user's behalf.
4. A file that comes back (copied in by hand) is picked up at the next plan
   build with no restart; the notice clears itself.
5. Recording is never blocked by a missing source. Bounce, export and stems
   REFUSE while a clip they would render is silent, naming the files. No
   silent holes in a deliverable.

Out of scope: an automatic disk search, project-wide relink by folder (default
below), AAF/OMF import (ADR-0123 already refuses at import), a source whose
frames are shorter than its region (separate fault).

Acceptance: with Kick_01.wav deleted, `show()` succeeds, the other tracks play,
one notice lists Kick_01.wav; restoring the file clears it on the next edit.

## 2. Design  (visual-designer)
N/A as a new faceplate: it reuses the Notifications panel
(ui/qt/src/notification_feed.h: held Warning entries, bell badge). Interaction
spec for the ui-engineer:
- One Warning entry per missing file: `Missing: Kick_01.wav (3 clips: Kick, Kick 2)
  expected at Audio Files/Kick_01.wav`, buttons `Locate...` and `Skip`.
- More than 5 files: one summary entry "12 audio files are missing" that opens a
  list dialog with the same two actions per row.
- The clip is drawn in the Edit window with a hatched "missing" fill and its
  name struck through (existing clip painter; no new asset).
Acceptance: a model test reads the entries; no screenshot is committed.

## 3. Contracts and integrations  (architect + owner engineer)
Merged FIRST, as its own small PR.
- ADR-0301 (this decision): a missing source is silence in the plan, reported as
  a standing set; relink is a model operation. Alternatives recorded in the ADR:
  (a) status quo, refuse the plan (rejected: one file stops everything);
  (b) silence from the audio callback on a read error (rejected: the RT path
  would branch on an error and the plan would still claim audio is there; silence
  must be a property of the plan); (c) refuse the session at Load (rejected: the
  owner could not open a session to repair it); (d) drop the clips from the
  document (rejected: destroys the user's edit).
- `contracts/api/include/sonora/api/missing_media.h` (new header, not appended to
  messages.h): `struct MissingSource { uint64_t source_id; std::string path;
  std::string reason; uint32_t clips; }`, `struct MissingMedia { std::vector<MissingSource> sources; }`,
  and `to_event` / `from_event` / `missing_media_event_problem` in the pattern of
  loop_preview.h. New `EventKind::MissingMedia`: a STANDING SET, replaced
  wholesale on each plan build whose set changed; empty clears; a client that
  attaches later is sent the current set (as for insert faults). The contract
  test confirms an older client ignores the unknown kind.
- Relink: new model operation `RelinkSource{source_id, new_path}` in its own
  header (the `Operation` variant is a known compile-time trap: add the one
  member, measure the compile). Self-inverse, one undo step. Path stored relative
  to the session folder when inside it (ADR-0018: the folder owns its media);
  otherwise the engine COPIES the file into the folder first (durably, the Save As
  rule) and relinks to the copy, so the session never points outside its folder.
  Refused during a take (ADR-0018 folder-change rule).
- Reserved numbers: ADR-0301 (contract PR carries it; the engine PR only
  amends its Status). Protocol: one bump for the new event kind and the
  operation; the COORDINATOR reserves the number when it launches S1. Session
  format unchanged (a Source already carries `path`).
- Fake: the UI test fake gains `set_missing(MissingMedia)` and records
  `RelinkSource`. Contract test: to_event/from_event round trip, malformed text
  gives a problem string, empty clears, unknown-kind tolerance.
Acceptance: `ctest -L api` green; contract lock updated; no other module touched.

## 4. DAW core  (rt-engineer)
Design: silence comes from the plan, never from an error path in the callback.
- `PlaybackController::registered()`: on `add_source()` failure return a
  tri-state instead of false: `Ready(slot)` / `Missing(reason)` (the
  `SourceSlot` type in plan_builder.h is control-internal, not a contract).
  "Source table full" stays a refusal: it is a limit, not a missing file. A
  failed file is remembered in `missing_` (path -> reason) and RE-TRIED at every
  `show()` (one header open each), so a restored file plays on the next plan. No
  slot is consumed for a missing file.
- `build_plan()` (plan_builder.cpp ~238): for a `Missing` source emit NO segment
  for that clip (a gap in the lane is already silence; neighbours and their
  fades are untouched). `PlanReport` gains `std::vector<MissingRef> missing`
  (source id, path, reason, clip count, track ids), filled on the control thread.
  The plan carries no new field: the audio thread and `DiskReader` see a plan
  with a hole, so there is no new RT code path. Verify `peak_chunk_demand`
  ignores the skipped clip, and that a crossfade or fade whose partner is skipped
  plays the neighbour alone (no zero-length division).
- `EngineControlServer::show_document()`: `show()` now succeeds; compare
  `last_report().missing` with the last said set and post the standing
  `MissingMedia` event only on change (the `unplayable_said_` /
  `silent_midi_said_` pattern). Replay to a late-attaching client.
- Runtime loss (file deleted or unreadable while playing): ASSUMPTION,
  unverified (section 12): the reader already turns a failed read into zeroed
  chunks and a counted error. This slice verifies it with a test and, if the
  count is not surfaced, folds it into the same notice at the next plan build;
  it adds nothing to the audio callback.
- Recording: the take writer touches only new files; the missing set never
  enters the record path. Test that recording with a missing source on another
  track writes the take intact and Stop closes it in-band (ADR-0009). Nothing in
  this change may refuse Record: a take must never be lost.
- Bounce / export / stems (`bounce_source.cpp`, `stems.cpp`, `stems_commands.cpp`,
  lossy bounce): before rendering, consult the missing set filtered to the clips
  the range and tracks reach; if non-empty, REFUSE with the existing error reply
  listing the files. No override in this PR (default below).
- Load of a session with missing media succeeds; the notice appears at the first
  plan. Autosave, recovery and the orphan offer (ADR-0018) never rewrite a
  missing source's path.
- `RelinkSource` handler: control thread only; copy-into-folder when outside;
  ordinary document edit, then `show()` rebuilds.
Deliverables / paths: engine/control/src/playback_controller.cpp and .h,
plan_builder.{h,cpp}, engine_control_server.cpp (new
`engine_control_server_missing.cpp` to stay under ~500 lines), bounce_source.cpp,
stems*.cpp, the operation header in common/model. `DiskReader` is unchanged
unless the runtime-loss check finds a gap.
Acceptance: `ctest -L control|core|model`; RTSan on the plan and process tests
shows no new finding (nothing is added to the callback).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor or host change.

## 6. UI  (ui-engineer)
- `ui/qt/src/control_adapter.cpp`: map `EventKind::MissingMedia` to a new
  `MissingMediaModel` (own file) fed by the replica; `locate(sourceId)` (file
  dialog -> `RelinkSource`), `skip(sourceId)`.
- Feed `NotificationFeed::setSource("missing-media", texts, Warning)` (held until
  the model drops them; `dismissRequested` = Skip: entry stays listed, toast
  muted).
- Edit window clip painter: hatched fill for clips whose source is in the set.
- Bounce/export dialogs show the engine's refusal text with a `Locate...` link
  opening the same list.
Acceptance: model tests against the fake (section 7); Locate and Skip reachable
by keyboard.

## 7. Tests  (tester)
Module ctest labels (ADR-0007 section 7); no wall-clock waits.
- control: delete one of two sources -> `show()` true; the other track's
  segments are in the plan, none for the missing clip; report lists it; restore
  the file -> next `show()` has the segment and an empty set.
- control: two clips share one missing source -> one entry, `clips == 2`.
- control: crossfade neighbour of a skipped clip plays alone.
- control: standing set posted once per change, not per edit; late attach gets
  it; empty clears. The "cannot be played" count test in
  test_mix_only_revision.cpp still passes for genuine refusals.
- control: recording with a missing source elsewhere: take file intact, closed.
- control: bounce, stems and lossy bounce refuse and name the file; a range that
  does not reach the missing clip renders.
- control: RelinkSource inside and outside the folder (copy), undo, refused
  while recording.
- core: reader serves a plan with a hole (zeros, no underrun counted); file
  removed mid-play zeroes and counts (the assumption).
- ui: `MissingMediaModel` and feed entries with the fake; Locate sends
  `RelinkSource`; Skip mutes the toast only.
- api: contract round trip (slice S1).
`tools/local-ci.sh --dry-run`: contexts sonora-engine, sonora-model, sonora-ui
(implementer pastes the output).

## 8. QA  (tester)
On a copy of the owner's session: rename Kick_01.wav; open; everything else
plays; the notice lists it with the expected path; edit and mix keep working;
Locate the file; it plays; Undo returns to silent and the notice returns.
Bounce while missing is refused. Record a new take with the file still missing.
Restore the file by hand with the notice open: it clears. 100-track session: no
extra CPU or xruns. Screenshots are not committed.

## 9. Quality checks
RT audit (rt-safety-auditor): the diff adds nothing under `Session::process()`.
ASan on control and core tests; TSan nightly. No file past ~500 lines
(`engine_control_server.cpp` is large: new code goes in a new file). Review
focus: the tri-state does not swallow other `add_source` errors; retry cost per
`show()` with many missing sources (one open each, bounded by the source count).
Docs: ADR-0301; a note in `brain/specs/session-format.md` on missing media; user
manual line.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`;
RT rules in CLAUDE.md.

## 11. Dependencies and order
Grouped by context: three PRs, in this order.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract: ADR-0301, `missing_media.h`, `EventKind::MissingMedia`, `RelinkSource` op header, fake, contract test | rt-engineer | M | high (contract) | opus | `ms-contract` | origin/main | contracts/api, common/model, UI fake, brain |
| S2 engine: tri-state registration, builder skips clips, report, standing event, runtime-loss check, record test, bounce/stems refusal, RelinkSource handler | rt-engineer | L | high (engine core, take must not be lost) | opus | `ms-engine` | S1 merged | engine/control, engine/core tests |
| S3 UI: `MissingMediaModel`, Notifications entries, Locate/Skip, hatched clips, bounce refusal text | ui-engineer | M | med | sonnet | `ms-ui` | S2 merged | ui/qt |
| S4 review of S2 | rt-safety-auditor | S | high | opus | n/a | S2 | n/a |
Integrator: none expected (S2 and S3 are serial).
PR titles: "contracts: MissingMedia event and RelinkSource (ADR-0301)";
"engine: a missing source plays silence for its clips only"; "ui: missing media
notice with Locate and Skip". S2 is already useful alone: the adapter maps the
event to a plain Notice line, so the owner's session works the day S2 lands; S3
adds the actions.

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does `DiskReader` already zero a chunk and count an error when a file vanishes or a read fails mid-play? ASSUMPTION, unverified. | Researcher: delete a source under a playing plan on the fake backend and read the reader's error counters and output. If it blocks or throws, that is a separate RT bug, fixed first. |
| Bounce with missing sources: refuse or warn? | Refuse, no override. A deliverable with holes is worse than an error. An explicit "render silence" option only if the owner asks. |
| Does Skip persist across Save/Load? | No. UI state for the run; the notice returns at the next Load. The lasting fixes are Locate or removing the clips. |
| Relink target outside the session folder | Copy into the folder, relink to the copy (ADR-0018). |
| Relink by folder (all siblings found in a chosen directory) | Follow-up item; v1 is per file. |
| Reason texts | "not found", "not readable", "not a WAV file" from `WavReader`'s error, verbatim, plus the path. |
| Notice cap | Individual entries up to 5, then one summary entry opening a list. |
| Protocol number | Coordinator reserves it when it launches S1. |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged (S2 then S3), one PR each
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
