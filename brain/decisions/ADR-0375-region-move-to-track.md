# ADR-0375: Move or copy a whole clip to another track by dragging

Status: Accepted (ui-engineer, 2026-12-12; plan `planning/plans/editing-copy-move-trim.md`, PR A).
Companion of ADR-0376 (PR B, tool sub-modes), merged first.

## Summary

A clip dragged with the Grabber (Time) or the Smart Tool's body onto another
track lands there, at the same time unless the drag also moved it sideways.
Ctrl or Alt held makes it a copy; Shift holds the time. The move is one
Compound of existing members (ADR-0368's `copy_range`, `clear_range`,
`paste_clip`, plus `RemoveRegion` and `SetClipGroup`): one undo step, no new
model operation, no protocol bump, no session format change.

## Context

The owner reported that copying and moving in the edit window was missing.
A region drag was horizontal only (`MoveRegion` names one playlist), so the
commonest edit gesture of the workflow we follow (ADR-0004) did not exist.
ADR-0368 already moves a time range across tracks with members the model
validates; the plan's default was to reuse it rather than add an operation.

## Decision

1. Gesture. A plain clip drag (`Drag::Kind::Move`, not a range, no sub-mode)
   reads the row under the pointer (`Drag::row_to`, `Drag::off_row()`). On its
   own row it is the old horizontal `MoveRegion`. On another row, or with
   copy held, the drop is `EditController::transfer_region`
   (`ui/qt/src/edit_region_drag.cpp`).
2. Keys. Ctrl or Alt copies (Ctrl as in the request, Alt as ADR-0368's range
   drag and the Mac-style Option; both, so neither hand is wrong). Shift
   holds the time; so does a sideways wobble under 6 px when the row changed.
3. What moves. The clip with its group or loop (ADR-0052). The destination is
   cleared under each piece only, never across a group's gap; a destination
   clip reaching into two pieces refuses the drop ("move it in two steps").
   Pieces keep gain, fades and inner crossfades; the group or loop is set
   again on the destination with `SetClipGroup`. Automation stays on the
   source track, as for a range (ADR-0368).
4. Refusals, held notices, nothing changed: MIDI clip or MIDI destination,
   different channel count (no down-mix), frozen source (move) or
   destination, Shuffle and Spot (a cross-track ripple of two tracks is not
   defined), no visible track. `SessionModel::release` now holds every
   refused Move drop, the range drag's included.
5. Preview. The clip in the hand is drawn on the destination row as a dashed
   outline (`draw_region_ghost`), with "Copy" for a copy; it is not drawn
   moved on its own row, which would show a landing that will not happen.
6. Selection follows the moved or copied clip.
7. Grabber Separation carry and Object keep moving along their own track
   only (ADR-0376); cross-track for them is a follow-up.
8. Track reorder: the name drag in the edit and mix windows sends
   `SessionModel::dropTracks` -> `EditController::move_tracks`. Read again
   for this ADR, no defect found in the model path; it is now covered past
   the first and last row, with picked tracks, a hidden row and a drop onto
   itself (`test_track_reorder_drag.cpp`). The QML drag itself is not run
   offscreen here (follow-up).

## Consequences

- No wire, model or format change; replication carries the Compound's
  members as for any paste.
- A copy is a new clip: a copied loop is a new loop, not a member of the old one.
