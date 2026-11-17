# ADR-0234: TrackPunch lit from the replica; Option-drag roll deferred

Status: Accepted (2026-11-14)

## Context
TrackPunch (`track.toggle_track_punch`, ADR-0043) is stored in `TrackMix::track_punch`
but had no control on screen. The Tracks list (`TrackListWindow.qml`) showed armed
tracks without it. The Option-drag roll gesture belongs in `EditWindow.qml`, which
another task holds.

## Decision
- `SessionModel` exposes `trackPunches` (a `QList<bool>` read from the replica,
  like `inputMonitors`, notified by `mixChanged`).
- `TrackListWindow` gets `session` and `shell`; armed rows show a `TP` button that
  is active only when `session.trackPunches[i]` is true and whose click sends
  `track.toggle_track_punch` with the track index.
- The Option-drag roll: the gesture logic (`RollDrag`, `roll_drag.h/.cpp`) and the
  component (`RollDragArea.qml`) are done and tested (amended 2026-11-15). Left of
  the press sets pre-roll, right sets post-roll, through `setPreRollText` /
  `setPostRollText`, so the 0-60 s refusal is the Transport window's. Instantiating
  it in the ruler of `EditWindow.qml` is pending, after ui.editing.grid_nudge merges.

## Rationale
A control that lies is worse than none: pressing TP does not light it; only the
replica does. A refused toggle (MIDI track, no such track) leaves it unlit and the
refusal is reported by the shell as for any command.

## Consequences
One new read-only property; no protocol or session-format change. The button is
visible only for armed tracks. The roll gesture is still missing until the follow-up.

## Amendment: instance wired
`RollDragArea` now sits over each time ruler in `EditWindow.qml` (it accepts only
Alt presses, so a plain click still reaches `rulerClick`); `main.cpp` exposes a
`RollDrag` as context property `rollDrag`. Open: `SessionModel` does not expose
frames-per-pixel, so `EditWindow.rollPixelsPerSecond` is the area's default 100,
not the zoom; the amount shown and sent is wrong at other zooms until a
read-only scale property lands. Drag feel needs a human run.

## Amendment 2026-11-15: loop and punch bands on the ruler
`EditWindow.qml` draws the loop range (neutral band, bottom edge) and the punch
range (record colour, top edge) on each time ruler from `TransportModel`'s new
`loopStartSeconds`/`loopEndSeconds`/`punchStartSeconds`/`punchEndSeconds`,
scaled by `rollPixelsPerSecond`; hidden while the range is unset. The task named
ADR-0196, which does not exist; this is the ADR that owns the ruler. Same
open point: the scale is the default 100 px/s, not the zoom.

## Alternatives
- A `punch` field in `TrackViewModel` rows: needs a new policy callback wired in
  `main.cpp`; duplicates replica state.
- Lighting on click (optimistic): rejected, it can lie after a refusal.
- Doing the drag now: blocked by the file hold on `EditWindow.qml`.
