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
- The Option-drag roll is deferred to a follow-up.

## Rationale
A control that lies is worse than none: pressing TP does not light it; only the
replica does. A refused toggle (MIDI track, no such track) leaves it unlit and the
refusal is reported by the shell as for any command.

## Consequences
One new read-only property; no protocol or session-format change. The button is
visible only for armed tracks. The roll gesture is still missing until the follow-up.

## Alternatives
- A `punch` field in `TrackViewModel` rows: needs a new policy callback wired in
  `main.cpp`; duplicates replica state.
- Lighting on click (optimistic): rejected, it can lie after a refusal.
- Doing the drag now: blocked by the file hold on `EditWindow.qml`.
