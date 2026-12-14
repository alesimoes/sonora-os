# Plan: ui.pitch.access - the Pitch editor where the plugins are

Status: approved (by the owner, in conversation, 2026-12-14)
Grade: difficulty M, risk med. One slice, ui-engineer.

## 1. Goal and user experience
The vocal Pitch Editor (ADR-0360) was reachable only from Edit > Edit Vocal
Pitch and the playlist menu. Add, keeping those two:

1. The track's insert menu (Mix slot menu; Edit header insert cells) starts
   with "Pitch Editor...". It opens the editor on the selected region of that
   track, greyed with the reason otherwise. Not a plugin, takes no slot.
   Audio tracks, capability available.
2. A track with pitch edits shows a "Pitch" marker beside its inserts; a click
   reopens the editor on the edited region. Only if no contract, model or
   session-format change is needed (none is: a tuned source has an edit list
   beside it, read by the interface).
3. Right-click on an audio region in the Edit window: "Edit pitch..." first,
   greyed with the reason. Automation lanes keep their menu, double-click
   keeps renaming.

Out of scope: a new shortcut, a toolbar button, a real-time tuner.

## 2. Design - shared menu and theme tokens; no new assets.
## 3. Contracts - N/A: none changes.
## 4. DAW core - N/A.
## 5. Plugins, DSP - N/A.
## 6. UI
`ui/qt/src/pitch_panel_tracks.cpp`, `pitch_tuned_tracks.cpp`,
`ui/qt/qml/PitchContextMenu.qml`, `PitchMarker.qml`, `HeaderInserts.qml`,
`InsertSlotMenu.qml`.
## 7. Tests - `ui/qt/tests/test_pitch_access.cpp` (ctest `ui_pitch_access`).
## 8. QA - the two menus and the marker, on a session with a tuned take.
## 9. Quality checks - `tools/pre-pr.sh`; files under about 500 lines.
## 10. Code standards - `.claude/rules/code-structure.md`, `testing-and-flakes.md`.
## 11. Dependencies and order - one PR, no dependency.
## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| The Edit header's inserts row is off by default | Marker and header menu live in that row; the region menu needs no setting |
## 13. Done = tests of section 7 pass, pre-pr clean.
