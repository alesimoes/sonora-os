# Plan: ui.groups_polish - groups polish (colour row, Groups list reachable, aligned track header)

Status: approved   (owner request, 2026-11-19)
Written by: ui-engineer   Dispatched by: lead   Architect sign-off: owner request, no contract change

## 1. Goal and user experience  (architect)
Three owner reports: the colour swatches leave the Create Group dialog; the
Groups list cannot be found below 1600 px; a track header looks misaligned
once its track is in a group. Out of scope: group behaviour.
Acceptance: swatches and link buttons inside the dialog; the list opens and
folds by `window.groups_list` at any width; header geometry is the same with
or without chips and the chips clear the meter.

## 2. Design  (visual-designer)
N/A - layout fixes inside existing screens; the folded rail gains a "Groups" label.

## 3. Contracts and integrations  (architect + owner engineer)
N/A - no wire change. One Interface-domain vocabulary entry, `window.groups_list`
(runs in the window, never reaches the engine), bound to Ctrl+Alt+Shift+U in
`keymaps/protools.json` and `keymaps/logic.json` (ours).

## 4. DAW core  (rt-engineer)
N/A - nothing on the audio path.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)
N/A - none.

## 6. UI  (ui-engineer)
`NewGroupDialog.qml` (Colour row in a Flow, Links buttons narrowed),
`GroupsList.qml` (open state shared with `SessionModel.groupsListOpen`, rail
label), `TrackHeader.qml` (chips left of the meter, centred on the controls
row), Edit menu line "Groups List" in `Main.qml` (one line; no new code there).
Edit Group stays reachable from the row menu and the chips' right-click menu.
Acceptance: `ctest -R ui_groups_polish`.

## 7. Tests  (tester)
`ui/qt/tests/test_groups_polish.cpp` (label ui), offscreen.
Acceptance: fails on the old QML (swatches outside, no command, chip over meter).

## 8. QA  (tester)
Create a group at 1280 and 800 px wide; toggle the list by key and by the rail.

## 9. Quality checks
No RT code. Files: new code in new files; existing large files grow by a few lines only.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`.

## 11. Dependencies and order
Single slice.
| Slice | Agent | Difficulty (S/M/L) | Risk (low/med/high) | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| groups polish | ui-engineer | M | med | sonnet | feat/ui-groups-polish | origin/main | ui/qt, keymaps, contracts/api command table |
