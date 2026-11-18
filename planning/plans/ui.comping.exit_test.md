# Plan: ui.comping.exit_test - Exit: a Pro Tools engineer comps a vocal without documentation

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-18
Verified against origin/main 4a5240dcf. Supersedes the draft of PR #732 (that PR landed the human checklist `docs/exit-tests/comping.md` and ADR-0183; this plan builds on both and does not redo them).

## 0. Verification: what exists, what is missing

| Piece | On main? | Finding |
|---|---|---|
| Human checklist, 6 sections, every box blank | yes | `docs/exit-tests/comping.md` (123 lines); ADR-0183 says the exit test is a human run. |
| Scripted model+window path | yes | `test_exit()` in `ui/qt/tests/test_comping.cpp` (ctest `ui_comping`): two takes, lanes shown, swipe, To Main by button and key, undo, refusal held, consolidate request/progress/failure. It starts from a fixture with the takes already made. |
| Take creation by loop record, the playhead audition, the "New comp" step, region-click pick, Quick Swipe | not in the script | The checklist covers them by hand only (sections 2, 3, 4.5, 4.8, 5). |
| Whole-lane "Make Main" | open | PR #997 (plan, slice A) owns it. This plan does not duplicate it; the exit script gets an optional step enabled when #997 lands. |
| Doc discrepancy | yes | `docs/comping-a-vocal.md:16` says `ctrl+alt+l` shows lanes; `keymaps/protools.json` binds `comp.toggle_lanes` to `ctrl+alt+shift+t` (`ctrl+alt+l` is `clip.loop`). A tester following the doc "without documentation" is misled by the doc. |
| `test_comping.cpp:577` red (BACKLOG 3284) | yes, known | Not touched or hidden here; the new test file is separate. |

The item is size S in progress.json but its text ends in "a person did it": an agent cannot tick it. This plan delivers everything a machine can do and leaves the human run open, as a partial PR (the title says so).

## 1. Goal and user experience  (architect)
Pass condition: a Pro Tools engineer, given the app and the Pro Tools key profile and no manual, loop-records three takes of a vocal, opens the take lanes, builds a comp by swiping across lanes, auditions it, consolidates, and can undo each step, finding every control where Pro Tools taught them to look, and never meeting a silent failure (every refusal is a held notice).

Scenario script (same steps for the machine run and the human run; keys from `keymaps/protools.json`):
1. Open a session with one mono vocal track on a connected input; select the Pro Tools profile.
2. Refusal first: arm, record with no connected input: held notice; Dismiss clears it.
3. Loop Record on, loop on; record three passes; the track has three playlists.
4. Show lanes (`ctrl+alt+shift+t`); New comp (`ctrl+alt+n`).
5. Swipe lane 1 (bars 1-3), Copy to Main (`ctrl+alt+c`); swipe lane 2 (bars 4-6), copy; click-pick a region on lane 3, copy. Each copy is one undo step.
6. A drag that ends over another lane stays on its own lane. A copy with nothing selected refuses with a held notice.
7. Audition from the start (`space`); loop the swiped range.
8. Consolidate with no range: held refusal. With bars 1-6 selected: progress with Cancel, one new region. Undo, Undo x3, Redo: each undo matches exactly one action.
9. (Enabled when #997 merges) Make Main on lane 2; one undo restores.
Out of scope: Autopunch, TrackPunch, video, surround, MIDI. Any claim that the exit test passed.
Acceptance: the machine scenario (section 7) is green; `docs/exit-tests/comping.md` and `docs/comping-a-vocal.md` agree with the keymap; the human run is listed as unverified until a person ticks it.

## 2. Design  (visual-designer)
N/A - no screen or faceplate is added or changed.

## 3. Contracts and integrations  (architect + owner engineer)
N/A - no header, wire, protocol or format change. No new ADR: ADR-0183 stays the decision and gets one dated update note (the machine scenario and how it relates to the human run). Reserved: ADR none, protocol none, format none.

## 4. DAW core  (rt-engineer)
N/A - no engine, model or session change. The scenario uses `FakeEngine` (contracts/api/testing) and existing model operations; the real engine and the audio thread are never reached.

## 5. Plugins, DSP, host
N/A - none.

## 6. UI  (ui-engineer)
No UI source change. If the scenario finds a missing control or a silent failure, that is a defect: a BACKLOG follow-up line routed to the ui-engineer, not a side fix in this PR. A refusal with no held notice is a finding; the expectation is never weakened.

## 7. Tests  (tester)
Slice B, new `ui/qt/tests/test_comping_exit_scenario.cpp`, target `test_ui_comping_exit`, ctest `ui_comping_exit`, label `ui` (wired like `ui_comping`, ui/qt/CMakeLists.txt:1034-1039, `QT_QPA_PLATFORM=offscreen`). It is the whole script of section 1, in order, in one `QQuickView`, driven only through `KeyRouter` with the real `protools.json` (no direct command calls), and `RecordingAdapter` over `FakeEngine`, as `test_exit` does. Waits are `QTest::qWaitFor` on observable state, never a sleep.
- Step 3 (loop record to three playlists). Unverified assumption: `FakeEngine` may not make a playlist per loop-record pass. First action of the slice: read `contracts/api/testing/include/sonora/api/fake_engine.h` for loop-record behaviour. If it does not, the test builds the three takes with the model's playlist operations after asserting the engine was sent `transport.loop_record`, `transport.record` and `transport.stop` for each pass, and a BACKLOG line records that take-per-pass is covered by the engine's own tests and the human run. Do not extend FakeEngine: it is a contract fake.
- Step 7 (audition): assert the engine is sent `transport.play` and loop-on; what is heard stays human-gated.
- `test_comping.cpp` is not edited (red at :577). No duplicated asserts from `test_exit`: the new file covers what it does not (steps 2, 3, 4 New comp, 5 click-pick and cross-lane drag, 7, 8 redo and the undo-per-action ladder). Step 9 runs only when the Make Main object exists; otherwise it prints why it did not run (never a silent skip).
- Step 8 asserts every undo changes exactly one region count (the checklist's "one undo = one action").
Commands: `tools/build-slot.sh tools/micro-build.sh`, then `ctest -L ui -R ui_comping_exit --output-on-failure`; run `--repeat until-fail:3` for flakes. Suite stays under 60 s.
Acceptance: green; a held notice removed in a local experiment (not committed) turns step 2 red.

## 8. QA  (tester)
Automatable (slice B): everything in section 1 except hearing and the real engine.
Owner/hardware gated, left open:
| Gate | Needs | Where recorded |
|---|---|---|
| Audio is what was played: no dropouts or silence on each take and on the comp; joins clean | ears, real engine, interface (UMC1820) | checklist 2.8, 5.1 |
| Loop record on the real engine makes one playlist per pass | connected input, real engine | checklist 2.3-2.7 |
| The engineer finds each control without documentation | a Pro Tools engineer (the owner or one they name), no docs open; the tester notes each hesitation | checklist as a whole |
| (unverified) key `alt+l` Loop Record matches Pro Tools | person | checklist 2.2 |
Rehearsal with the fake engine, by anyone: `sonora-ui --demo --fake-engine --keymap keymaps/protools.json --scene edit_comping` (`--list-scenes` for others; isolate `XDG_RUNTIME_DIR` so nothing reaches the owner's running engine). A rehearsal ticks no box of the checklist. Screenshots are not committed.
Slice A adds this rehearsal paragraph and a "Machine check" column (the test step that covers each row) to the checklist.

## 9. Quality checks
No RT audit (no audio path), no sanitizer change. code-reviewer at pleno: the scenario drives keys only, no direct command call, no sleep, every step asserts state and not just a return value; every key quoted in the docs is grepped against `protools.json`. Files under about 500 lines (split helpers into `test_comping_exit_steps.h` if it grows). Docs to update: `docs/comping-a-vocal.md:16`, `docs/exit-tests/comping.md`, ADR-0183 update note.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no wall-clock waits), `gates-and-checks.md` (no test skipped or loosened to get green; an unverified step is said so).

## 11. Dependencies and order
No contract PR. Independent of #997 (disjoint files: #997 touches EditWindow.qml and `test_comping_make_main.cpp`); step 9 turns on when #997 lands. If both are ready, land #997 first; neither waits for the other. One PR for the group.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier (haiku/sonnet/opus) | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| B Scenario test over FakeEngine | tester + ui-engineer | M | med (one test target, no production code) | sonnet | sub/ui.comping.exit_test/scenario | origin/main | ui/qt/tests/test_comping_exit_scenario.cpp, ui/qt/CMakeLists.txt (one target block) |
| A Docs: fix `ctrl+alt+l` in the how-to; rehearsal paragraph and Machine-check column in the checklist; ADR-0183 update note | ui-engineer | S | low | haiku | sub/ui.comping.exit_test/docs | slice B (needs its step numbers) | docs/comping-a-vocal.md, docs/exit-tests/comping.md, brain/decisions/ADR-0183-comping-exit-test-is-a-human-run-checklist.md |
Integrator: the slice B agent. A follows B on the same branch.
Single PR title: ui.comping.exit_test (partial: the human run waits for a person): machine scenario over the fake engine, checklist and how-to corrected

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does FakeEngine make a playlist per loop-record pass? (unverified) | If not, build takes through model operations and assert the transport commands (section 7). Do not extend the contract fake here. |
| `alt+l` (Loop Record) is bound `"verified": false` | Leave as is. The test asserts what the keymap says; the human run settles whether it matches Pro Tools. A researcher quote of the published Pro Tools key list only if the human run fails. |
| Who is the Pro Tools engineer, and when? | Owner decision. Default: the owner runs the checklist on a build with the UMC1820 and ticks it; recorded under "waits on the owner". |
| Are comp joins clean at the default crossfade? (assumption) | Settled only by the human run, checklist 5.1. Hand the researcher a join-click-level measurement only if a tester reports a click. |
| Item tick | The coordinator leaves `ui.comping.exit_test` open (doing) after this PR; it closes only with the signed human run. |

## 13. Done =
- [ ] contract PR merged (N/A, none needed)
- [ ] slices A and B merged into the feature branch by the integrator
- [ ] `ctest -L ui -R ui_comping_exit` passes, command and output in the PR
- [ ] QA: rehearsal run once with `--fake-engine`; human run listed as unverified
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
- [ ] (separately, human) checklist ticked on a commit by a person: closes the item
