# Plan: ui.track_menu_followups - follow-ups of ui.track_context_menu (#1029)

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: lead, 2026-11-19 (task text)
Grade: S / med.

## 1. Goal and user experience  (architect)
1. Mute, Solo and Record Arm in the Track menu set every selected track to
   the opposite of the RIGHT-CLICKED track's state (plan ui.track_context_menu
   section 1). `TrackHeader.qml` passes its track through `trackMenuRequested`
   to `TrackMenu.showOn(x, y, track)`. Opened from the toolbar button there is
   no clicked track: the first selected track stays the reference (follow-up
   note: decided here, unchanged from #1029).
2. `GroupMenu.qml`: "Edit Group..." is the first line. The double-click on a
   group row still renames in place (unchanged).
3. QA of the header M/S buttons and keys on a selection: one test per control;
   no behaviour change.
Out of scope: wire, contract, engine, key map changes.
Acceptance: `ui_track_selection_controls` and `ui_group_manage` pass.

## 2. Design  N/A - no new visual element.
## 3. Contracts  N/A - UI-local; no ADR, no reserved numbers.
## 4. DAW core  N/A.
## 5. Plugins, DSP, host  N/A.
## 6. UI  (ui-engineer)
`TrackHeader.qml`, `EditWindow.qml` and `Main.qml` (signal and handler carry
the track), `TrackMenu.qml`, `GroupMenu.qml`; header M button gets the object
name `editMute<N>`.
## 7. Tests  (tester)
`ui/qt/tests/test_track_selection_controls.cpp` (new), `test_group_manage.cpp`.
## 8. QA scenarios
Select two tracks, one muted; right-click the muted one: Mute unmutes both.
## 9. Docs  N/A.
