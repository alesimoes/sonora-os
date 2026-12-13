# Plan: automation-clear-button - a Clear button on every automation lane

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-12
Item: owner request 2026-12-12 ("precisa ter um botao para limpar a automacao"); no BACKLOG id yet, the coordinator adds the line.

## 1. Goal and user experience  (architect)
Today automation is cleared only by selecting a breakpoint or range and pressing Delete / Ctrl+B
(`EditController::automation_clear`, `ui/qt/src/edit_automation.cpp:405`). Nothing clears a lane.
Flow: the track shows its lanes (disclosure triangle); each lane header (Volume, Pan; Volume Trim folded into Volume by ADR-0373,
`EditWindow.qml` ~line 160) gets a small "Clear" button at the right of the name row. One click
removes every breakpoint of that lane as ONE undoable edit (Compound of at most one op; see 4).
No dialog: Undo (Ctrl+Z) is the safety net, and the status line says "Cleared Pan on Guitar; Undo
brings it back".
- After the clear the lane has no points, so the lane is removed from the model (the same result
  `clear_range_op` documents: no point outside means the lane is removed). ADR-0027 section 1: a
  parameter is automated only when the mode plays lanes AND its lane has points. So the parameter
  plays its STATIC value: `TrackMix` gain / pan (Volume, Pan; since ADR-0373 a Volume lane is an offset on the fader),
  in every mode including Read. Off already plays them. The fader therefore shows the document's
  static value, not the last value the lane held; this is the same as a track that never had a lane.
  UNVERIFIED: that `mix_model.cpp` shows the static value (not a stale played value) in Read after the
  clear; the UI test asserts it (7).
- Button disabled (greyed, tip "No automation on this lane") when the lane has no points.
- Track level: command "Clear All Automation on Track" (Edit menu): one Compound of the lane ops
  of the track's non-empty lanes (cheap: the three ops reuse the same builder). No header button
  for it (default; keeps the lane header uncluttered).
- Range selection: the button always clears the WHOLE lane, ignoring any selection. Edit > Clear
  (Delete / Ctrl+B) is unchanged and keeps clearing the selected point or range.
- Refused: the track's mode is a writing mode (Touch, Latch, Write, Trim, Write/Trim) and the
  transport is rolling: the engine writer is feeding that lane, so a clear would race the pass.
  The button stays enabled (the reason is the tip), the command returns the held reason
  "stop the transport before clearing a lane that is being written"; nothing changes. Stopped, any
  mode clears. Read/Off while rolling clear freely (the lane edit swaps the plan like any edit).
- Out of scope: plugin/send/mute lanes (the header shows only the three fixed lanes today; the
  clear builder takes `AutomationParam`, so the later lanes inherit it), clearing all tracks, a
  confirmation dialog.
Acceptance: clicking Clear on a lane with points empties it in one Undo step; Undo restores every
point; the button is disabled on an empty lane; a range selection does not narrow it.

## 2. Design  (visual-designer)
N/A - a 18x16 `SButton` in the existing lane header, text "Clear", `fontPx: Theme.textCaption`,
right-aligned in the name row, existing theme tokens, no new asset. Tip carries the reason when
disabled or refused.

## 3. Contracts and integrations  (architect + owner engineer)
No contract or protocol change. Reuses `model::EditAutomation` (`operations.h:599`) with
`from=0`, `to=kMaxInteger` (2^53-1), `points` empty; the applier (`common/model/src/apply_mix.cpp:292`)
already accepts it and removes a lane left empty. No new Operation, no format change, no SSP method.
ADR: 0372 (reserved; the ADR travels with this PR): records "whole-lane clear is an `EditAutomation`
over the full range with no points", the static-value rule, the refusal rule, and why no model
operation. Protocol version: none. Fake/contract test: N/A (no new seam).
Catalog (`docs/protocol/ssp/v1/coverage.json`): `automation.clear_lane` and
`automation.clear_track` as `"excluded": "view_only"`, why "Selection-driven UI gesture;
automation.edit takes an explicit lane and range (an empty point list clears it)". Verify that last
claim with the coverage test before writing it; if `automation.edit` rejects empty `points`,
say so in the ADR and keep view_only anyway (no contract change in this PR).
Keymaps: no default key (`keymaps/protools.json` / `logic.json` untouched; the keymap rules allow
only existing bindings and Delete/Ctrl+B already mean Edit > Clear). Menu entries: Edit >
"Clear Automation Lane" is NOT added (the button and the selected-lane context are enough); Edit >
"Clear All Automation on Track" is.

## 4. DAW core  (rt-engineer)
N/A engine and model are untouched. Controller work (ui-engineer, below). The op is a model edit
that goes through `submit`, so the audio thread sees it as a plan swap, as every lane edit.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - no DSP.

## 6. UI  (ui-engineer)
- `ui/qt/src/automation_edit.h/.cpp`: new `bool clear_lane_op(Id track, const AutomationLane&,
  EditAutomation& out)`: false when the lane has no points; `aim(out, lane)`, `from=0`,
  `to=kMaxInteger`, no points. (`edit_automation.cpp` is 571 lines: put the controller methods in a
  new `ui/qt/src/edit_automation_clear.cpp`, do not grow it.)
- `EditController`: `bool clear_automation_lane(int track, int lane, std::string& why)` and
  `bool clear_automation_track(int track, std::string& why)` (declared in `edit_controller.h`
  near `automation_clear`, line 1078; one submit through `submit_lane_ops`, gesture
  "Clear Automation", so a multi-lane track is one Compound and one Undo). Refusal check for the
  writing modes while rolling through an injected transport/mode query (constructor-injected or the
  existing snapshot; engineer follows what `step_automation_mode` reads). `note_lanes_hidden` not
  needed (explicit lane).
- `session_model_commands.cpp`: register `automation.clear_lane` (args track, lane; follow how
  `comp.toggle_lanes` passes the row from QML) and `automation.clear_track`; Edit menu entry.
- `SessionModel`: `autolaneHasPoints` per track/lane for the disabled state (next to
  `autolaneNames`, `session_model_state.cpp:188`), refreshed on every snapshot.
- `EditWindow.qml` lane header: the button (`objectName: "autolaneClear" + track + "_" + lane`).
Acceptance: as section 1.

## 7. Tests  (tester)
- Model/undo: `common/model/tests` (existing automation test file): EditAutomation full range, no
  points, removes the lane; undo restores identical points; Compound of three lanes undoes as one.
- UI by behaviour area, new `ui/qt/tests/test_automation_clear.cpp`, label as test_automation:
  clear_lane_op false on empty; whole lane cleared with a range selected (selection ignored);
  Edit > Clear still clears only the range; one undo step; track clear is one undo step and
  skips empty lanes; refused while rolling in Latch/Touch/Write with the held reason and no undo
  step, allowed stopped and allowed in Read; button disabled state (`autolaneHasPoints`);
  after clear in Read the strip's static gain/pan equals the document's (the unverified item above).
- Add a screenshot scene `ui/qt/src/scenes/` (not committed) with an enabled and a disabled button.
- Run narrow: `tools/micro-build.sh` (what the diff reaches); `tools/pre-pr.sh`.
Acceptance: the tests pass; coverage test passes with the two new ids.

## 8. QA  (tester)
Draw a volume ride, click Clear: fader returns to its static value, Undo restores the ride; Pan
lane untouched; empty lane's button disabled; select a range then click Clear: whole lane goes;
Latch + play: refused with the reason; stop: clears; track-level command with two lanes: one Undo.

## 9. Quality checks
RT: none touched (no engine file). Files under ~500 lines (new cpp for the controller code). Review
focus: refusal rule reads real transport state; Undo grouping; no wall-clock waits in tests.
Docs: user page for automation (`docs/`) gets one line on the button and the static-value rule.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
No contract PR (none needed). One feature, one PR; slices on one sub-branch each only if split,
default is a single implementer.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A. op builder, controller, commands, catalog, QML button, tests, ADR-0372, docs | ui-engineer | M | med | sonnet (pleno) | feat/automation-clear-button | origin/main | `ui/qt/src/automation_edit.*`, `edit_automation_clear.cpp`, `edit_controller.h`, `session_model_commands.cpp`, `session_model_state.cpp`, `ui/qt/qml/EditWindow.qml`, `coverage.json`, tests, `brain/decisions/ADR-0372-*.md`, `brain/INDEX.md` |
| B. review | code-reviewer | M | med | sonnet | n/a | A | n/a |
Integrator: none. Single PR title: "ui: Clear button on each automation lane (one undo step), Clear All Automation on Track (ADR-0372)"

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Button clears the range or the lane | Whole lane; Edit > Clear keeps the selection |
| Track-level clear now or later | Now, menu command only (a Compound of the same ops) |
| Writing mode while rolling | Refuse with a held reason; stopped is allowed |
| Value after clear | Static fader/pan of the document, in every mode (ADR-0373) |
| Confirmation dialog | None; Undo |
| Key binding | None |
| Does `automation.edit` accept empty points | Check in the coverage test; stays view_only either way |

## 13. Done =
- [ ] contract PR: N/A
- [ ] slice A done, ADR-0372 in the PR and INDEX
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
