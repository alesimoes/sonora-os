# Plan: ui.editing.rest-5 - what is really left of the five editing items

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: given (2026-11-17)
Items grouped: ui.editing.waveform, .selection, .commands, .modes, .smart_tool.
The `progress.sh` notes are stale. Checked against origin/main by grep.

## 1. Goal and user experience  (architect)
Closed by reference (nothing to build):
- waveform: PR #471 (`.spk` overview cache), plan `planning/plans/ui.editing.waveform.md`.
- selection: PR #705 (SelectionLink, linked selection, Ctrl-click non-contiguous
  tracks, ADR-0167; `ui/qt/src/selection_link.h` "Ctrl-click, non-contiguous tracks").
- modes: PR #693 (Shuffle ripple for move, trim, nudge, spot, Strip Silence, Loop,
  ADR-0153). No "not built yet" text for Shuffle spot or trim remains in
  `edit_controller.cpp` or `edit_separate.cpp`; the leads were already fixed.
  Left over: Shuffle with a grouped clip refuses on purpose, owned by
  `ui.editing.clip_groups`, not here.
- smart_tool: PR #697 (Zoomer, Scrubber, ADR-0158), #814 (bound into the Edit
  controller); Pencil exists (`Tool::Pencil`, ADR-0096, `sample_edit`).
- commands: Insert/Delete Time #473 (`EditController::insert_time/delete_time`,
  `ui/qt/src/scenes/edit_insert_time.cpp`), cut/copy/paste/clear/duplicate/repeat/
  separate #86 #107, cross-session paste #651/#794.

Truly missing (the only open part, in `commands`): gestures that refuse a
multi-track selection with "... on several tracks is not built yet; select one
track" (`EditController::refuse_several`, `edit_clipboard_ops.cpp:120`), and
"batch fades are not built yet" (`edit_fades.cpp:106,199`). Call sites:
Consolidate (`edit_comping.cpp:251`), Fades dialog (`edit_fade_dialog.cpp:25`),
Fade to Start/End and Fading a selection (`edit_fades.cpp:62,73,84`), Trim to
the insertion point (`edit_separate.cpp:164,176`). Also the stale file comment
at `edit_controller.h:17` ("refused by name ... Shuffle").
Flow: select the same range on several tracks, apply the command; it applies to
every selected track as ONE undo step, or refuses whole, never half.
Out of scope: MIDI comping, video, surround, grouped-clip Shuffle.
Acceptance:
- `grep -rn "refuse_several" ui/qt/src` finds no caller left (function removed).
- `grep -rn "batch fades are not built" ui/qt/src` finds nothing.

## 2. Design  (visual-designer)
N/A - no new screen; the existing Fades dialog and Edit window are reused.

## 3. Contracts and integrations  (architect + owner engineer)
N/A - UI-controller only, submitted through the existing compound-operation
path; no header in `contracts/`, no wire, no format change.
ADR: to be reserved by the coordinator (only if the all-or-nothing multi-track
rule is judged a decision; default: none, it follows ADR-0153's compound).
Acceptance: N/A.

## 4. DAW core  (rt-engineer)
N/A - nothing on the audio thread.

## 5. Plugins, DSP, host
N/A - none.

## 6. UI  (ui-engineer)
Slice A (fades): make Fade to Start/End, Fading a selection and the Fades
dialog run per selected track and per cut, collected into one compound; a
selection crossing several cuts or regions fades every one (replaces batch
refusal). Slice B (trim, consolidate): same for Trim to the insertion point and
Consolidate. Remove `refuse_several`; fix the header comment.
Paths: `ui/qt/src/edit_fades.cpp`, `edit_fade_dialog.cpp`, `edit_separate.cpp`,
`edit_comping.cpp`, `edit_clipboard_ops.cpp`, `edit_controller.h`.
Acceptance: the greps of section 1; a refused track (MIDI, locked) refuses the
whole gesture with its name in the reason and changes nothing.

## 7. Tests  (tester)
One test file per behaviour area in `ui/qt/tests/` (fades, trim, consolidate on
several tracks): one undo step, all-or-nothing, a refused track changes nothing.
Label `ui` (the module's ctest label). Command: `tools/micro-build.sh`.
Acceptance: the new tests pass; the old single-track tests still pass.

## 8. QA  (tester)
Select a range across 3 tracks and fade, trim, consolidate; undo once restores
all; include a locked track. Screenshots are not committed.

## 9. Quality checks
No RT path touched. Files stay under ~500 lines: `edit_fades.cpp` and
`edit_controller.h` are large, so split before adding (new header per domain).
Reviewer: all-or-nothing semantics and undo grouping.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
No contract PR. A then B, same files family, one feature branch.
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| A multi-track fades, batch fades | ui-engineer | M | med | sonnet | sub/ui.editing.rest-5/fades | origin/main | edit_fades.cpp, edit_fade_dialog.cpp |
| B multi-track trim, consolidate, remove refuse_several | ui-engineer | M | med | sonnet | sub/ui.editing.rest-5/trim | A | edit_separate.cpp, edit_comping.cpp, edit_clipboard_ops.cpp, edit_controller.h |
| C tests | tester | M | low | sonnet | sub/ui.editing.rest-5/tests | A, B | ui/qt/tests |
Integrator: ui-engineer of slice B.
Single PR title: ui.editing.commands: Edit commands on several selected tracks, batch fades

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Does one refused track refuse all? | Yes, all-or-nothing, with the track named |
| Grouped-clip Shuffle | Stays refused; belongs to ui.editing.clip_groups |
| Mark the 5 items done in progress | Coordinator after the PR merges (waveform, selection, modes, smart_tool already done) |

## 13. Done =
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
