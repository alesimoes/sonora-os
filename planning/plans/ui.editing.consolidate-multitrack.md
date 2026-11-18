# Plan: ui.editing.consolidate-multitrack - Consolidate on several selected tracks, one undo step

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-17
Every section is filled or says `N/A - <reason>`.

## 1. Goal and user experience  (architect)
PR #957 made fades and Trim act on a range spanning several tracks. Consolidate
still refuses (`EditController::consolidate_request`, `ui/qt/src/edit_comping.cpp`:
"Consolidate renders one track at a time; the range covers N tracks. ... Nothing
was consolidated.") because the engine runs one `session.consolidate` job at a
time (`ConsolidateJob`, `engine/control/include/sonora/consolidate_job.h`) and
`follow_consolidate()` lands each result as its own `Compound` (`consolidate_commit`),
so N tracks would be N undo steps.

Flow: select a range over tracks A, B, C, press Consolidate. One progress
indication runs (overall fraction), then every track's range is one region of a
new file and a single Undo restores all three. If anything cannot be done the
whole operation is refused or abandoned, names the track, and nothing changed
(no region, no pool entry, no file left in "Audio Files/").
A selected region (not a range) stays single-track; a MIDI track in the
selection refuses the whole, by name (as today for one track).
Out of scope: consolidating different ranges per track; parallel renders;
Render Clip Gain on several regions (separate item); changing the Consolidate dialog (there is none).
Acceptance: on 3 tracks one `edit.undo` removes all three new regions; one
`edit.redo` restores them; a refusal leaves `document_->current()` revision unchanged.

## 2. Design  (visual-designer)
N/A - no new screen. The existing held notice and Consolidate progress are reused;
only the notice texts change (they name the track). No dialog changes, so no
screenshots (section 8).

## 3. Contracts and integrations  (architect + owner engineer)
Decision (design, with the alternative rejected):

- CHOSEN: one engine batch job. `session.consolidate` accepts several tracks;
  `ConsolidateJob` renders them one after another on its one worker thread
  (`render_range` is reused unchanged), holds every `RenderedRange`, and at the
  end `follow_consolidate()` commits ONE flat `model::Compound` labelled
  "Consolidate" holding every track's `AddSource` + placement members
  (`Compound` may not nest: `kMaxCompoundMembers` 256, none a Compound;
  timeline-model spec). One revision, one update, one undo step by construction.
- REJECTED: keep per-track jobs and have the UI queue N `session.consolidate`
  commands. Each commit is its own Compound and its own undo step; making them
  one step would need the UI to send a hand-built Compound, with the engine
  having already put files and pool entries in place (cancel or a later failure
  would leave earlier tracks changed). Also the one-job-at-a-time guard refuses
  the second command while the first runs, so the UI would have to sequence on
  events. The same "land all at the end as one Compound" idea done inside the
  engine IS the chosen design, which is why it lives in `engine/control`, not the UI.
- REJECTED: render tracks in parallel. Disk throughput is the shared, unmeasured
  resource and a recording must never compete with it (see below); sequential is
  predictable. Open measurement for the researcher in section 12.

Behaviour decisions (each fails whole, loudly, at start where possible):
- Up front, before any render, in a new `consolidate_check_batch()`: every track
  exists, is audio, playlist and range accepted by the model (existing
  `consolidate_check` per track); the total Compound member count (per track
  1 AddSource + placement members, summed) is at most `kMaxCompoundMembers`,
  else refused naming the count; disk space: estimated bytes
  (sum of frames x channels x bytes per sample of the session format) plus a margin
  against `platform::free_bytes(session folder)`, refused with needed vs free.
  The first failing track is named: `"<track name>: <reason>. Nothing was consolidated."`
- Cancel (`session.consolidate_cancel`): the worker stops at the next block of
  the current track; `collect()` reports cancelled and the server removes EVERY
  file already rendered, commits nothing, event Cancelled "nothing was changed".
- A track failing mid-render (I/O error, disk full): the batch stops, every file
  of the batch is removed, nothing is committed, event Failed with the track's name.
- Commit: all-or-nothing in one `document.apply`. Each track is re-checked against
  the document as it is NOW (it may have moved while rendering); a track removed
  or a model refusal refuses the whole, removes all files, names the track. No
  partial commit, ever.
- Take recording: `session.consolidate` is refused while a take is in flight
  (already so). NEW: starting a recording is refused while a consolidate job is
  active ("consolidate is running; cancel it or wait"), single or batch. Why: a
  long N-track render competes with the take's disk writes (overruns), and losing
  a take is the worst outcome; failing loudly at the record press beats degrading
  silently. If a take is nevertheless in flight at commit time (cannot happen once
  the guard exists; kept as a defence) the commit is refused whole.
- Session changed or closed while rendering: unchanged (files removed, Failed).

Wire (SMALL FIRST CONTRACT SLICE, its own PR, merged before slices 2 and 3):
- `contracts/api/include/sonora/api/consolidate_argument.h`: add key
  `tracks=<id>[:<playlist>][,<id>[:<playlist>]...]` (2 to N ids, no duplicates, N at most
  the compound limit) as an alternative to `track=`/`playlist=` (giving both is
  refused), sharing one `start`/`end` and one optional `name` (empty name: each
  track gets "<track> Consolidated"; a given name is a prefix: "<name> <track>").
  `ConsolidateArgument` gains `std::vector<TrackPlaylist> extra` (the first track stays in
  `track`/`playlist`, so every existing caller and test is unchanged);
  `format_` and `parse_` handle it; parse refuses a duplicate id and an unknown key
  as today (an older engine refuses `tracks=` loudly, it never consolidates only the first).
- Events: no new kind. `EventKind::Consolidate` keeps its fields; `frame` is the
  OVERALL fraction in thousandths, `insert` the track being rendered (or the
  first one for Done), `text` of Failed/Cancelled names the track. Documented in
  `messages.h`; no layout change.
- Protocol version: bump needed (a version-N engine would refuse the key as unknown
  and the UI must know it can send it); capability "session.consolidate_batch" so the UI
  falls back to the one-track refusal on an older engine.
- ADR: amends ADR-0031 section 6 (consolidate); new ADR carries the decision above.
- Fake implementation: `contracts/api/testing/src/fake_engine.cpp` parses the
  batch argument and records one batch request, emits Running/Done as for one track.
- Contract tests: `contracts/api/tests/test_wire.cpp` (argument round trip,
  every refusal), `test_fake_engine.cpp`.
Deliverables / paths: the three files above plus `brain/decisions/ADR-<reserved>.md`.
Reserved numbers (ADR, protocol, format): ADR `to be reserved by the coordinator`;
protocol version `to be reserved by the coordinator`; format: none (no session or window change).
Acceptance: `ctest -R 'api_|wire|fake'` of those targets green via `tools/micro-build.sh`;
`tools/pre-pr.sh` clean (ADR and protocol numbers reserved).

## 4. DAW core  (rt-engineer)
`engine/control` only; control and worker threads, never the audio thread (nothing in
`Session::process()` changes; rt-safety-auditor confirms by reading the diff).
- `consolidate_job.{h,cpp}`: `start()` takes `std::vector<ConsolidateRequest>`; worker loops
  tracks, overall permille = (i + f) / n, cancel polled between and inside; `Result` carries
  a vector of {request, rendered} and `failed_track`; on any failure the worker removes the files it
  made (so no orphan even if the server dies).
- `consolidate.{h,cpp}` (412 lines now: add the batch pieces in a NEW `consolidate_batch.{h,cpp}`,
  do not grow it): `consolidate_check_batch`, disk-space estimate (a pure function, injectable
  `free_bytes` for tests), `consolidate_commit_batch` building one flat Compound out of the
  per-track `plan_members` results and applying it once.
- `engine_control_server.cpp` (already huge; only the two handlers' bodies move into a small
  `consolidate_commands.cpp` the server calls; no new logic added in place): batch argument
  to requests, up-front check, record-start refusal while the job is active, follow/commit.
- To verify first (assumption, not read): ids of several `AddSource` in one Compound. The single
  path uses `add.source.id = now.next_id`; with N sources in one compound each must get a
  distinct id (`next_id + k`, or the applier assigns). The implementer reads
  `common/model/src/apply*.cpp` and writes the test before the code.
Acceptance: section 7 tests green; single-track behaviour byte-identical (existing
`consolidate` ctest unchanged and green).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no processor or host change; the render reuses `render_range` as it is.

## 6. UI  (ui-engineer)
Bound to the section 3 argument.
- `EditController::consolidate_request` returns a list: range selection over
  `selected_tracks()` (audio tracks only; a MIDI track in the set refuses the whole,
  by name); region selection stays one track. Remove the "one track at a time" refusal.
- `ui/qt/src/consolidate_send.h` (`send_consolidate`) writes `tracks=` when more than one;
  `session_model_commands_comping.cpp` (`edit.consolidate`) and `session_model_commands_clip.cpp`
  (Render Clip Gain, single region, unchanged in behaviour) adapt to the new return type.
- Engine without the capability: keep today's refusal text (it names the cause).
- Progress and notices: existing Consolidate event handling; Failed text already shown verbatim.
Deliverables / paths: `ui/qt/src/edit_comping.cpp`, `edit_controller.h`, `consolidate_send.h`,
`session_model_commands_comping.cpp`, `session_model_commands_clip.cpp`.
Acceptance: `ui_comping` and `ui_clipboard` green; the test at
`ui/qt/tests/test_clipboard.cpp:1091` (expects "one track at a time") is rewritten, not deleted.

## 7. Tests  (tester)
- `engine/control/tests/test_consolidate_batch.cpp` (new, ctest label `consolidate`): 3 tracks give one
  revision and one undo step; undo restores, redo restores; cancel mid-track 2 leaves no file and no
  revision change; track 2 failing (injected render failure) removes track 1's file and names track 2;
  disk-space refusal before any file exists; member-count refusal; commit with a track removed while
  rendering refuses whole and removes all files; record start refused while the job is active;
  a take in flight refuses the start. Failure injection through the job's injected render function
  (constructor injection, no globals).
- `contracts/api/tests` (slice 1) and `ui/qt/tests/test_comping.cpp` / `test_clipboard.cpp` (slice 3):
  multi-track request is built and sent; MIDI-in-selection refusal names the track; no-capability fallback.
- No wall-clock waits: the job is driven through `finished()` / progress-bounded waits.
- Local contexts touched: contracts/api, engine/control, ui/qt (`tools/micro-build.sh` picks them).
Acceptance: `tools/micro-build.sh --files-from` over the test files, exit 0, ctest names listed in the PR.

## 8. QA  (tester)
Scenarios: 3 audio tracks, range over all, Consolidate, one Undo; cancel at about 50%; a MIDI track in the selection;
start a take during the render (refused); fill the disk (small tmpfs session folder) refuses up front.
Screenshots: none. No dialog or scene changes (a held notice has no committed scene). If the
ui-engineer adds a dialog it must regenerate the affected scenes under `docs/images` (shots.py is the daemon's job).

## 9. Quality checks
ASan on `consolidate` tests; TSan on the job (worker vs control thread: cancel flag, permille, result handover);
RTSan not applicable beyond confirming `Session::process()` untouched. rt-safety-auditor reads the
record-start guard (it must be a plain flag read on the control thread). File size: `engine_control_server.cpp`
must not grow; new code in new files, each under about 500 lines. code-reviewer focus: all-or-nothing on every
exit path, no orphan files, single-track unchanged. Docs: ADR, `brain/specs/timeline-model.md` untouched (Compound unchanged), keymaps README line on Consolidate.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `build-lock-and-machine.md`.

## 11. Dependencies and order
contract PR -> engine slice and UI slice (UI starts from the contract branch, in parallel) -> integrator -> one PR.
The contract PR merges alone first (CLAUDE.md: contracts first); the second PR is the feature (engine + UI + tests together).
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| 1 Contract: batch argument, capability, fake, wire tests, ADR | rt-engineer (contract owner) | M | high | opus | sub/consolidate-multi/contract | origin/main | contracts/api/**, brain/decisions |
| 2 Engine: batch job, checks, one Compound, record guard | rt-engineer | L | high | opus | sub/consolidate-multi/engine | slice 1 | engine/control/** |
| 3 UI: multi-track request, send, notices | ui-engineer | M | med | sonnet | sub/consolidate-multi/ui | slice 1 | ui/qt/** |
| 4 Tests and QA | tester | M | med | sonnet | sub/consolidate-multi/tests | slices 2, 3 | tests, QA run |
Integrator: integrator agent. Slice 1 is its own PR "contract: session.consolidate takes several tracks (ADR to be reserved)".
Single PR title (slices 2 to 4): "ui.editing.consolidate-multitrack: Consolidate on several selected tracks as one undo step".

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Distinct source ids for N AddSource in one Compound (unverified) | implementer reads the applier and tests first; if ids are not assigned, the batch commit sets `next_id + k` |
| Disk throughput of a sequential multi-track render beside a live take (unmeasured, assumption) | refuse record start while running; researcher measures a 3-track 10-minute render's write rate on the target USB stick to size the space margin |
| Disk-space margin | needed bytes x 1.1 plus 64 MB free after; refusal names needed and free |
| Total member cap 256 with many regions in range | refuse whole naming the count; no auto-splitting into several undo steps |
| Name with several tracks | empty gives "<track> Consolidated" each; a given name is a prefix |
| Region selection across tracks | stays single-track; only range selection is multi-track |
| Older engine without the capability | keep the one-track refusal text |
| Should record start really be refused during a job (behaviour change for single-track) | yes; a loud refusal at the press beats overruns mid-take |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
