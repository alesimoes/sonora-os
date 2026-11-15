# ADR-0219: Zoomer and Scrubber bound into the Edit window

Status: accepted. Amends ADR-0158 section 4 (closes it).

## Decision
1. `Tool` gains `Zoomer` and `Scrubber`; `tool_name` says so. Commands
   `tool.zoom` (F5) and `tool.scrub` (F9) already exist in the vocabulary and
   now set them. `tool.next` still cycles the five Edit tools only.
2. Pointer logic is `EditController::view_press/view_move/view_release` in
   `ui/qt/src/view_tool_gestures.cpp`, calling `ui/edit_tools`. Zoomer: drag a
   box = `zoom_rect`, click = `zoom_click`, Alt-click zooms out. Scrubber:
   drag locates through the existing transport locate (`scrub_position`) and
   asks a UI-side auditioner for a speed from `scrub_rate`, 0 on release.
3. Neither tool submits an operation: no undo entry, session revision
   unchanged, no engine command and no wire message (ADR-0006).
4. Buttons Z and S are `ViewToolButtons.qml`; instantiating it in the tool row
   of `EditWindow.qml` is a follow-up (that file is held elsewhere).

## Unverified
Scrub audition latency on hardware.
