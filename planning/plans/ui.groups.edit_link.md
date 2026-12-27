# Plan: ui.groups.edit_link - An Edit group links edits on the timeline

Status: implemented on feat/edit-groups, not yet built or tested
Written by: ui-engineer (from `planning/reviews/2026-12-27-usability-editing.md`, item 2)   Dispatched by: lead   Architect sign-off: pending

## 1. Goal and user experience
Kick and Snare in an Edit group: a range dragged on one covers both, and a clip
moved, trimmed, faded, cleared or gained on one does the same on the other, in
one undo step. A suspended group links nothing.
Why it is a plan and not part of the fix: ranges are easy (the range commands
now act on every selected track), but a clip gesture previews and submits one
region (`Drag::region`). Linking ranges alone would leave a drum kit half linked.
Out of scope: groups across hidden tracks beyond the rule in section 12; MIDI.
Acceptance: section 7.

## 2. Design
The selection band and the drag ghost are drawn on every member. No new control;
the note in `NewGroupDialog.qml` (`newGroupEditNote`) goes when this lands.
Ctrl+Shift+G suspends and resumes the selected track's group.

## 3. Contracts and integrations
No wire or format change: `kGroupEdit` is stored already. Amends ADR-0287
section 2 ("Selection, Edit (stored, not yet honoured)") in the same PR.

## 4. DAW core
N/A - the edits are existing model operations in one Compound.

## 5. Plugins, DSP, host
N/A - none touched.

## 6. UI
1. `edit_group_link.{h,cpp}`: `linked_rows(rows)` = the rows plus their
   `group_peers(kGroupEdit)`, one hop, ascending. Pure, tested alone.
2. Range press, drag and Shift-extend select `linked_rows` (through `picked`
   when they are not a run); the scene already draws one band per picked track.
3. A clip press resolves the peers' clips with the same start and end on each
   member and carries them as `Selection::objects`, so Move, Clear, Cut,
   Duplicate, Nudge and Clip Gain follow through the picks code.
4. Trim and fade drags apply the same edge delta or length to those clips via
   `submit_trims` and `FadePlan`; the preview becomes one playlist per track.

## 7. Tests
`ui_group_edit_link`: range, move, trim, fade, clear and gain on a two-track
group, each one undo step; a suspended group and a Mix group link nothing; a
frozen member refuses the whole edit.

## 8. QA
A multitrack drum session: Delete Time, trim and move on one member; every
member stays in step.

## 9. Quality checks
Code review on the refusal paths. `edit_gestures.cpp` is at about 500 lines:
new code goes in new files. Docs: `docs/user/keys-groups-scrolling.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| Ranges and clip picks (6.1-6.3) | ui-engineer | M | med | sonnet | feat/group-edit-link | main with fix/editing-usability | `ui/qt/src/edit_group_link.*`, `edit_gestures.cpp`, `edit_picks.cpp` |
| Trim and fade (6.4) | ui-engineer | M | med | sonnet | same, after the first | first slice | `edit_drag.h`, `edit_gestures.cpp`, `edit_fade_plan.cpp`, `timeline_scene.cpp` |

Single PR title: An Edit group links edits on the timeline

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| A member's clip does not start and end where the pressed one does | leave it alone and say so in a held notice |
| A hidden member | edited too, as the group's purpose is staying in step; the notice names it |
| Editing one member alone | suspend the group, as for the mix attributes |

## 13. Done =
- [ ] both slices on one branch, section 7 passing
- [ ] ADR-0287 amended, dialog note removed
- [ ] `tools/pre-pr.sh` clean
