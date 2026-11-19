# Plan: ui.mix_group_align - Mix strips keep one geometry when some are in a group

Status: approved   (owner decision 2026-11-19)
Written by: ui-engineer   Dispatched by: lead   Architect sign-off: owner decision, no contract

## 1. Goal and user experience  (architect)
A strip in a group shows a chip row; everything below sat 16-20 px lower than on ungrouped strips, so the dB scales no longer lined up. The chip row is now reserved on every strip (Master included) whenever any track is in a group; with no group anywhere it is absent and the fader keeps its length. Out of scope: Edit track header (checked, stays equal).
Acceptance: pan, inserts, sends, output, fader zone have equal y and height on grouped and ungrouped strips; ungrouped mix fader unchanged; un-grouping restores the layout.

## 2. Design  N/A - no new visual element.
## 3. Contracts and integrations  N/A - no contract; `SessionModel.anyGroupTagged` is a UI-local property.
## 4. DAW core  N/A - none.
## 5. Plugins, DSP, host  N/A - none.
## 6. UI  (ui-engineer)
`ui/qt/src/session_model*.{h,cpp}` (one property), `ui/qt/qml/ChannelStrip.qml` (row height reads it).
Acceptance: as section 1.

## 7. Tests  (tester)
`ui/qt/tests/test_mix_group_align.cpp`, ctest `ui_mix_group_align`, offscreen.
## 8. QA  N/A - geometry test covers it.
## 9. Quality checks
No RT path. Files under 500 lines.
## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.
## 11. Dependencies and order
| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| all | ui-engineer | S | low | pleno | fix/ui-mix-group-align | origin/main | above |
