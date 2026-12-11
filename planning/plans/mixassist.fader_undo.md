# Plan: mixassist.fader_undo - Undo a Mix Assistant apply of faders alone

Status: approved   (bug fix, scope set by the coordinator's assignment)
Written by: rt-engineer   Dispatched by: coordinator   Architect sign-off: coordinator task, 2026-12-10

## 1. Goal and user experience  (architect)
After Apply of a plan that moves only faders, Edit shows "Undo Mix
Assistant", enabled; one Ctrl+Z restores every fader; Redo sets them again.
A fader moved by hand after the apply is never overwritten by Undo/Redo.
Out of scope: undo of hand fader moves (ADR-0009 §3).
Acceptance: the tests of section 7 pass.

## 2. Design  (visual-designer)
N/A - no new screen; the existing Edit menu item gets its label.

## 3. Contracts and integrations  (architect + owner engineer)
N/A - no api/wire change: the compound's label already crosses. ADR-0366
records the History semantics.
Reserved numbers (ADR, protocol, format): ADR-0366; no protocol bump.

## 4. DAW core  (rt-engineer)
`common/model/src/apply.cpp` (is_undoable), `operations.h`
(kMixAssistStepLabel), `engine/control` mix_assist_service / commands /
plan (receipt keeps reapply values, redo path), dispatch Redo hook.
Control thread only; nothing reachable from Session::process() changes.
Acceptance: `test_mix_assist_commands`, `test_mix_assist_service` pass.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
No code change: SessionModel reads the replica's History. The "Applied N
steps. Undo: Edit > Undo Mix Assistant" message becomes true as is.
Acceptance: `test_ui_undo_history` passes.

## 7. Tests  (tester)
engine/control/tests/test_mix_assist_commands.cpp: faders-only apply is
one step with label, Undo restores, Redo reapplies; a hand move is left
alone by Undo and Redo. ui/qt/tests/test_undo_history.cpp: Edit enables
with "Undo Mix Assistant".

## 8. QA  (tester)
Mix Assistant > Gain scope > Apply; Edit menu; Ctrl+Z, Shift+Ctrl+Z.

## 9. Quality checks
No RT path touched; file sizes unchanged in scale.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all | rt-engineer | M | high | opus | this branch | main | above |
Integrator: none. Single PR title: Mix Assistant: a faders-only apply is one Undo/Redo step (ADR-0366)

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Undo after a hand fader move | step moves alone, values untouched (ADR-0366 §3) |

## 13. Done =
- [ ] tests of section 7 pass
- [ ] `tools/pre-pr.sh` clean
