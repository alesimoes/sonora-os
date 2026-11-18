# Plan: ui.comping.promote_and_punch_followups - promote a lane to main, and the punch/loop record follow-ups

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-18
Verified against origin/main 17ce6b0b6 (git grep, BACKLOG lines 990, 1266, 3224-3226).

## 0. Verification: what is done, what is missing

| Item | On main? | Finding |
|---|---|---|
| Promote a playlist or lane to the main playlist (BACKLOG 1266) | partly | The engine and model half is done: `SetActivePlaylist` (operations.h:206), `EditController::choose_playlist` (edit_playlists.cpp:84), command `track.playlist_choose` (session_model_commands_track.cpp:109, the playlist selector menu). No `promote` symbol exists because none is needed in the model: a lane IS a non-active playlist (ADR-0031 section 1), so making one active makes the old main a lane. Missing: the lane header (EditWindow.qml:473-510) has only "To Main" (range copy, `comp.copy_to_main`), no whole-lane "Make Main". |
| Refused `transport.punch_selection` surfaced; record not sent when refused (BACKLOG 3224) | no | key_router.cpp:196-202 sends the punch and then the record without looking at the reply; the engine refuses the punch with loop record on, with a take open, or with no selection (conformance "punch range and rolls at the authority"). |
| Punch range cleared when the take ends (3225) | no, undecided | Nothing clears it; main.cpp:812 only reads state. |
| Bar-button record path tested like the key path (3226) | no | Only `test_record_punches_selection` (test_play_range.cpp:411) covers the key path through `KeyRouter::invoke`. `RecordButton.qml` goes through `shell.recordCommand` and `ShellModel`, not that code. |
| Set Autopunch Locators key (BACKLOG 990) | no, and blocked | `keymaps/logic.json:20` documents the chord as unconfirmed: Apple's guide lists no default key for it (ADR-0043). The item itself says "once quoted from Apple's guide". Inventing a chord breaks the no-guessing rule. |

Dropped from this plan: the Autopunch key. Default: leave the BACKLOG line open and add nothing. A researcher run (quote the Logic Pro User Guide key command list for Set Punch Locators by Selection and its default chord, if any) re-opens it. Nothing else of items 1-3 is done on main.

## 1. Goal and user experience  (architect)
1. Lane view: every take lane header gets "Make Main" (click). The lane becomes the track's active playlist; the former main playlist shows as a lane. One undo step. No range needed (unlike To Main). Refused while a take is open, with the existing held notice.
2. Record over a selection (key or the bar's record button) with loop record on: the operator sees why, a held notice "Punch refused: loop record is on" (the engine's wording for the other refusals); the record is NOT sent when the punch was refused.
3. A punch range made by Record-over-selection ends with the take: when that take ends the punch is cleared (PUNCH chip goes out). A range the operator set with Set (Transport window or bar PUNCH) stays, as before.
4. The bar-button record path behaves exactly like the key path (same punch, same refusal, same clear).
Out of scope: Autopunch key, TrackPunch, QuickPunch record mode, MIDI, video, surround, assistant.
Acceptance: the behaviours above, each pinned by a test of section 7.

## 2. Design  (visual-designer)
N/A - one button in the existing lane header, same SButton as "To Main"; the held notice reuses the record refusal line. Placement default: left of "To Main", caption "Make Main", width 64.

## 3. Contracts and integrations  (architect + owner engineer)
No contract change. Decision: reuse `track.playlist_choose` (argument = the lane's name) for Make Main; no new catalogue command, no protocol bump, no format bump, no wire message. The punch refusal comes back on the existing reply of `transport.punch_selection`. Decisions are recorded as dated "update" notes in ADR-0049 (Make Main = playlist choose) and ADR-0234 (implicit punch lifetime, refused punch gate), not a new ADR. Reserved: ADR none (next free on main is 0295 if the coordinator wants one), protocol none, format none.
Acceptance: `tools/pre-pr.sh` shows no protocol or ADR conflicts.

## 4. DAW core  (rt-engineer)
N/A - the engine already refuses and replies; no audio-thread change. Unverified assumption: the reply to `transport.punch_selection` reaches the UI before the UI needs to send the record (see section 12).

## 5. Plugins, DSP, host
N/A - none.

## 6. UI  (ui-engineer)
Slice A (comping): lane header "Make Main" in `ui/qt/qml/EditWindow.qml`, objectName `makeMain<block>_<lane>`, invoking `track.playlist_choose` with the lane's name through `edit.shell`; dimmed while a take is open. The comping scene is regenerated.
Slice B (record path, high risk): in `ui/qt/src/key_router.cpp` move the Record-over-selection logic into one small unit (new `record_punch.{h,cpp}`, injected seams: selection range, replica settings, sender, notice sink) used by both `KeyRouter` and the bar button's route in `ShellModel`, so there is one path, not two. Behaviour: pre-check from the replica (loop record on, a take open, no selection) and refuse locally with the held notice, record not sent; otherwise send the punch, wait for its reply, and send the record only on Ok. The unit remembers "this punch was implicit"; when the transport leaves Recording (and is no longer record-ready) it sends `transport.clear_punch` once and drops the flag. An explicitly set range never carries the flag. Files: key_router.cpp (shrinks), shell_model.cpp (already large: one call into the unit, nothing inline), main.cpp seam wiring.
Acceptance: section 7 commands pass; screenshots of the comping scene (header with Make Main) committed under `docs/images`, opened by the author.

## 7. Tests  (tester)
- New `ui/qt/tests/test_comping_make_main.cpp` (ui_comping label): Make Main on a lane makes it active, the old main appears as a lane, one undo restores; refused during a take. test_comping.cpp:577 is red today (BACKLOG 3284): do not touch or hide it; a new file keeps this apart.
- New `ui/qt/tests/test_record_punch.cpp` (ui label), through FakeEngine, key path and bar-button path both: selection + stopped -> punch then record; loop record on -> notice held and no `transport.record` sent (regression test written first, fails on main); take open -> not asked; implicit punch cleared when the take ends, explicit one kept; a second Record press mid-take leaves the range.
- Existing `test_record_punches_selection` stays green unchanged.
Commands: `tools/micro-build.sh` (what the diff reaches), then `ctest -L ui` on the touched targets, all through `tools/build-slot.sh`.
Acceptance: all pass; the regression test fails on main without slice B.

## 8. QA  (tester)
Scenarios: comp two takes, Make Main on take 2, undo; loop record on + selection + R: notice, nothing records; Record-over-selection, stop, PUNCH chip off; explicit Set, record, stop, chip stays; the bar record button for each. Screenshots are not committed except the comping scene above.

## 9. Quality checks
No RT audit (no audio path). code-reviewer at opus tier for slice B (record path): a refused punch never reaches record, no double clear, no clear while a take is open. Files under about 500 lines (shell_model.cpp is over: add nothing beyond one call). Docs: ADR-0049 and ADR-0234 update notes; BACKLOG ticks by the coordinator.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md` (no wall-clock waits: wait on the reply), `gates-and-checks.md`.

## 11. Dependencies and order
No contract PR. One feature PR, "UI record and comping follow-ups", two slices on disjoint files. Slice B is the risky one; if it stalls, A ships alone and B follows.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A Make Main on the lane header | ui-engineer | S | low | sonnet (QML plus a scene screenshot, so pleno over haiku) | sub/comping-make-main | origin/main | EditWindow.qml, scenes/edit_comping.cpp, test_comping_make_main.cpp |
| B record-over-selection unit, refusal, implicit punch lifetime, bar path | ui-engineer | M | high (record path: a wrong send starts or loses a take) | opus | sub/record-punch-path | origin/main | key_router.*, record_punch.*, shell_model.cpp (one call), main.cpp, test_record_punch.cpp |
| C ADR update notes | architect | S | low | haiku | with B | origin/main | ADR-0049, ADR-0234 |
Integrator: the ui-engineer of slice B.
Single PR title: ui.comping + ui.record.punch_loop: Make Main on a take lane; a refused punch stops Record; an implicit punch ends with the take

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does the reply to `transport.punch_selection` arrive before the record is due? (unverified assumption about the control channel) | Verify in test_record_punch.cpp with FakeEngine and in the conformance "punch range and rolls" rig. If replies are only asynchronous, send the record from the reply handler, never fire and forget. Hand to the researcher only if the conformance run disagrees. |
| Clear the implicit punch at take end? | Yes, UI side, flagged implicit. A stale PUNCH chip would silently limit the next Record to a range (a lost take risk); Pro Tools' range is the selection, not a setting. |
| Where does the clear live, engine or UI? | UI. The engine cannot tell implicit from explicit without a wire change; not worth a protocol bump. |
| Is Make Main also a key command? | No; mouse only. A key needs a command and a keymap decision (Pro Tools has no default). |
| Autopunch Locators key? | Not planned; blocked on a quotation from Apple's published key command list (researcher task). |

## 13. Done =
- [ ] contract PR merged (N/A, none needed)
- [ ] slices A, B, C merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
