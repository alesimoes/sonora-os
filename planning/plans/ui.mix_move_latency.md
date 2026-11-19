# Plan: ui.mix_move_latency - a pan or fader move during playback feels instant

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-19

Source: owner, "a mixagem é feita com a música tocando". Measured cause:
`brain/research/2026-11-19-mix-move-latency.md` (PR #1034). Method checked:
UI bench drives the real `Main.qml` with `FakeEngine` + `ReplicaDocument`
offscreen (software backend) and counts process-wide `operator new`; engine
bench drives `InProcessEngine` on `drivers/fake` at real-time pace. Counts and
ratios are stable; absolute ms carry host-load noise (32-track UI: 110 vs
52 ms on two runs). The budgets below are therefore stated in allocations
(deterministic) first and in ms with headroom second.

Checked not done on main (2026-11-19, origin/main 784de012b):
`git log origin/main -S'mix_only'`, `--grep='mix move'` find nothing; on main
`MixModel::panDrag` (ui/qt/src/mix_model.cpp:396) still calls
`session_.panDrag` -> `ctl_.set_pan` (one `SetMix` per move) unless the track
is in a written ride; `PlaybackController::show()` rebuilds the plan on every
revision. `ui.mix_edit_sync` (#1030) merged only its plan; its slice D
(ChannelStrip.qml:68 `shownTrim`) is not implemented yet.

## 1. Goal and user experience  (architect)

The user plays the session and drags a pan knob or a fader (mouse, wheel,
fine with Ctrl). The sound follows the hand with no perceptible lag, the
knob/fader follows the pointer at the display rate, and nothing else in the
window stalls, at 8, 32 and 100 tracks with 200 regions each.

Exact behaviour (binding for every slice):

- **Press**: the UI records the press value `v0` of the dragged control and
  of every member of its active mix group (relative offsets kept as today),
  sends `ParameterChange{Touch}` for each of them (dragged track first).
- **During the drag**: each move updates a UI-local "held value" for the
  dragged track and its group members and sends `ParameterChange{Move}` for
  each (dragged track, then members). **No model operation is submitted
  while held.** The strip shows the held value (`MixModel` already keeps the
  hand value as `pan_value_` / ride gain for written rides; that path
  becomes the path for every hold). Group members follow live, audibly and
  visibly, because they get their own Moves, not because of a document edit.
- **Release** (mouse release, `onCanceled`, strip destroyed): send
  `ParameterChange{Release}` for each held track, then submit ONE
  compound `SetMix` carrying the final value of the dragged track and every
  member that changed (one revision, one replication update, one plan
  question for the engine). If the final value equals `v0` for all, no
  operation. Undo: unchanged policy - `SetMix` is not undoable today
  (common/model/src/apply.cpp:77), so the drag still pushes nothing; whether
  mix moves become undoable is out of scope (see section 12).
- **Escape while held**: send `Move{v0}` then `Release` for each held track,
  submit nothing; the control snaps back to `v0`. (Small new behaviour: the
  hold already exists; Escape is caught on the window's key handler while a
  hold is active.)
- **Wheel**: one notch = begin, one move, release, one `SetMix` (as today
  but through the same hold code). A wheel burst coalesces: a release timer
  of 250 ms after the last notch ends the hold (event-driven Qt timer, not a
  wall-clock test dependency; tests drive it with an injected clock).
- **Automation**: in Write/Touch/Latch the lane records the Moves as today
  (the engine already writes a lane from Move/Touch/Release, ADR-0027 §3); at
  release **no** `SetMix` (the static stays, exactly as the written ride
  does today). In Read/Off and Trim modes the release commits the `SetMix`
  (for Trim, the trim value). Touch releases on `Release`, Latch holds until
  stop, as today.
- **Client crash or disconnect mid-drag**: no `SetMix` was sent, so the
  document keeps `v0`. The engine's `forget()`
  (engine/control/src/engine_control_server.cpp:2545) releases the touches
  and re-applies the document's gain; slice B makes it re-apply pan and trim
  too (verify first; today it calls `apply_gain`, which may or may not cover
  pan). Result: the sound returns to the saved mix, nothing is lost, the take
  is untouched. An engine crash mid-drag loses only the unsent hold, which
  was never saved.
- **Two clients**: a remote client sees the held value through the existing
  parameter echo / meters path only if it does today; otherwise it sees the
  final value at release. Acceptable: the document is the shared truth.

Out of scope: making mix moves undoable; plugin parameter drags (already
`PluginParameterChange`); send-level and aux faders are in scope only if
they share `MixModel` hold code (they do: ADR-0022 rides) - same rules.

Acceptance: section 7 budgets pass; QA scenarios of section 8.

## 2. Design  (visual-designer)

N/A - no visual change; the controls look and move as today.

## 3. Contracts and integrations  (architect + owner engineer)

**No contract or wire change.** `ParameterChange` with
`Gesture{Move,Touch,Release}` (contracts/api/include/sonora/api/messages.h:391)
and compound `SetMix` already carry everything; no protocol version bump, no
session format change, so no contract-first PR.

One ADR, travelling with slice B (engine), not a standalone PR:
**ADR-0296 "Mix-only revisions do not rebuild the playback plan"** (number
to be confirmed/reserved by the coordinator at dispatch; next free on main is
0296). It records: a revision whose operations are all mix-only (`SetMix`,
send levels, mute/solo if they are atomics) updates the mix atomics through
`apply_mix()` and skips `build_plan()`/publish/`serve()`; the classifier is
an allow-list (unknown op => rebuild), so a new op type is safe by default.

The UI hold rule (no model op while held, one at release) is recorded in the
same ADR as a section, since it is the client half of the same decision.

## 4. DAW core  (rt-engineer)

Slice B: `engine/control/src/playback_controller.cpp`, a new
`engine/control/src/revision_kind.{h,cpp}` (classifier: does a revision's
op list touch only mix state), `engine_control_server.cpp` call site and
`forget()` pan/trim restore. Constraints: nothing on the audio thread
changes; the mix atomics path is the existing one; the skip happens on the
control thread before `build_plan`. Must not skip when the revision also
changes anything a plan reads (regions, inserts, routing, track count,
lanes, folder membership, mute if plan-resolved). Allow-list, default
rebuild.

Slice D (notice once per fault): `PlaybackController` posts "the session as
edited cannot be played" once per distinct fault (keyed by the failing source
path / error kind); cleared when a build succeeds. Small, control thread.

Acceptance: counter test - 250 `SetMix` revisions on 32x200 Rolling =>
`plans built` == 0 (was 250), mix atomics equal the document after each;
a mixed revision (SetMix + region move) => exactly 1 plan. Fd-exhausted run
=> 1 notice for 250 moves.

## 5. Plugins, DSP, host

N/A - no processor or host change.

## 6. UI  (ui-engineer)

Slice A (the first and probably sufficient win): generalise the written-ride
hold in `ui/qt/src/mix_model.cpp` (`beginPan/panDrag/endPan`,
`beginRide/ride/endRide`, send/aux rides) so every hold keeps the value
locally, sends Moves for the track and its group members, and commits one
compound `SetMix` at release (none in written modes, none if unchanged);
Escape cancels; wheel coalesces. Group membership read the way the
current `SessionModel::panDrag`/group apply reads it (verify where group
follow happens today: common/model/src/apply_group.cpp vs the UI). Split
`mix_model.cpp` first if it would pass ~500 lines (new `mix_hold.{h,cpp}`).
QML change limited to the strip MouseAreas (Escape, show held value) - do
**not** touch ChannelStrip.qml line 68 (`shownTrim`); that is
`ui.mix_edit_sync` slice D.

Slice C (only if A's bench misses the release-move budget or other edits
still stall): per-track notification in `session_model.*` - a mix-only
revision emits `mixChangedAt(track)` / row-scoped signals instead of the five
window-wide ones, and strips read per-index getters (`stripPan(i)`) instead
of whole-list properties (`session.pans[index]`, MixWindow.qml:416). This
touches the same files as `ui.mix_edit_sync` slices A-D: **C waits until
ui.mix_edit_sync's PR merges** and starts from that main.

Slice E (line 68 guard): not in this plan; done by `ui.mix_edit_sync`
slice D. If that plan is dropped, the lead moves it here as an S/low haiku
slice.

## 7. Tests  (tester)

- `ui/qt/tests/test_mix_hold.cpp` (label `ui`): FakeEngine records
  messages. Drag of 240 moves => 240x(1+members) Moves, 1 Touch and
  1 Release per track, **exactly 1 model request** at release (0 in
  Write/Touch/Latch, 0 if final == v0); Escape => 0 requests, last Move ==
  v0; group of 3 => members' Moves keep offsets; destroyed strip mid-hold =>
  Release sent and 1 request; wheel burst with injected clock => 1 request.
- `ui/qt/tests/measure_mix_move_ui.cpp` promoted from the research scratch
  into a ctest (label `ui;perf`, RUN_SERIAL, counts not wall time for pass):
  per held move at 8 / 32 / 100 tracks, **allocations <= 200** (was 9 k /
  65 k / 475 k) and **zero model requests**; reported ms p50 must be
  **< 2 ms at 100 tracks** (was 221 ms) - informative in CI, asserted only
  on allocations. The release move (one `SetMix`) at 100 tracks: reported;
  budget **< 16 ms** (one frame at 60 Hz) after slice C, informative before.
- `engine/control/tests/test_mix_only_revision.cpp` (label `engine`):
  classifier allow-list table test (every op type in the `Operation` variant
  listed once; a new op without a row fails the test), plan count as in §4,
  `forget()` mid-drag restores gain, pan and trim to the document.
- `engine/control/tests/measure_mix_move.cpp` (label `engine;perf`): 250
  SetMix at 100x200 Rolling drain in **< 3 s** (was > 280 s), allocations per
  move **< 500**.
- Notice test: fd-exhausted (injected source-open failure, not prlimit) =>
  1 event for 250 revisions; a success then a new failure => 2.

## 8. QA  (tester)

On the native build with the owner's kind of session (32+ tracks, many
regions), transport playing: drag pan and fader on a track, on a group
member, on a bus; wheel; Escape mid-drag; drag in Touch, Latch and Write and
check the lane; kill the UI mid-drag and confirm the engine returns to the
saved mix and recording/playback continues; journal shows no per-move lines.
Isolated `XDG_RUNTIME_DIR`, never the owner's engine. No screenshots committed.

## 9. Quality checks

RTSan on the engine targets touched (micro build); rt-safety-auditor on
slice B (control-thread only, but it decides what the audio thread hears);
TSan on test_mix_only_revision. File sizes: `mix_model.cpp`,
`engine_control_server.cpp` (already large: add code in new files, not
there), `playback_controller.cpp`. Code review focus: allow-list default,
group member offsets, written-mode no-commit, Release always sent (every
exit path). Docs: ADR-0296; `docs/` mixer user note on Escape.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no wall-clock
asserts; perf tests assert counts), `gates-and-checks.md`. RT rules in
`CLAUDE.md`.

## 11. Dependencies and order

Smallest safe win first. Three PRs, each a complete slice group:

1. **PR 1 = slice A** (UI hold): alone removes causes 1 and 2 *during* the
   drag (no revision per move => no window-wide sync, no plan build). Lands
   first, from main, now.
2. **PR 2 = slices B + D** (engine: mix-only skip + ADR-0296, forget()
   restore, notice once). Independent files; can run in parallel with PR 1.
   Removes the remaining one-rebuild-per-release and other mix edits
   (typed values, automation-off moves) and the notice flood.
3. **PR 3 = slice C** (per-track notify), only if PR 1's bench shows the
   release move or other edits above budget; waits for `ui.mix_edit_sync`'s
   PR to merge (same files: `session_model.*`, `ChannelStrip.qml`,
   `MixWindow.qml`).

| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A UI hold, one SetMix at release, Escape, groups | ui-engineer | M | med | sonnet | feat/ui.mix_move_latency-hold | main | ui/qt/src/mix_model.*, new mix_hold.*, ChannelStrip.qml MouseAreas, MixWindow.qml key handler, ui/qt/tests/test_mix_hold.cpp, measure_mix_move_ui.cpp |
| B mix-only revisions skip plan rebuild, forget() restore, ADR-0296 | rt-engineer | M | high | opus | feat/engine.mix_only_revision | main | engine/control/src/playback_controller.cpp, new revision_kind.*, engine_control_server.cpp (call site only), tests, brain/decisions/ADR-0296-* |
| D notice once per fault | rt-engineer | S | med | sonnet (same agent as B is acceptable: opus) | same as B | main | playback_controller.cpp, notice test |
| C per-track notification | ui-engineer | L | med | sonnet | feat/ui.mix_move_latency-notify | main after ui.mix_edit_sync | ui/qt/src/session_model*.{h,cpp}, MixWindow.qml, ChannelStrip.qml |
| E line 68 guard | - | S | low | haiku | - | - | owned by ui.mix_edit_sync slice D; not done here |

Integrator: none needed (each PR is one agent's slice group).
PR titles: "mix: a held pan/fader sends only live moves, one SetMix at
release (ui.mix_move_latency A)"; "engine: mix-only revisions skip the plan
rebuild, notice once per fault (ADR-0296, ui.mix_move_latency B+D)";
"ui: per-track mix notification (ui.mix_move_latency C)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Where do group members follow today: document (`apply_group`) or UI? | Slice A verifies first; members get their own Touch/Move/Release from the UI either way, and the release `SetMix` names every member explicitly. |
| Does `forget()` restore pan/trim (it calls `apply_gain`)? | Slice B checks; if not, it restores all three. Test required. |
| Should mix moves become undoable (Pro Tools undoes fader moves? no, it does not by default) | Keep not undoable; separate item if the owner asks. |
| Does a remote client see the held value live? | No new behaviour; final value at release. |
| Which ops are "mix-only" (mute/solo may be plan-resolved) | Allow-list starts with `SetMix` and send levels only; widen after reading plan_builder. |
| Bench ms on a loaded host are noisy | Assert allocations and counts; ms reported, not gating. |
| Real GL frame timing (`QSG_RENDER_TIMING`) on the owner's Intel GPU was never measured | Researcher measures it after PR 1 on the owner's machine; if a held move still misses a frame, slice C goes ahead. |
| Disk reader cost of one `serve()` per plan (unmeasured) | Moot for mix-only after B; researcher measures if other edits stay slow. |

## 13. Done =
- [ ] contract PR merged - N/A, no contract change
- [ ] PR 1 (A) and PR 2 (B+D) merged; PR 3 (C) merged or closed as not needed with bench evidence
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
