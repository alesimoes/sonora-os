# ADR-0210 - Wiring the nudge value into the edit window

- Status: Accepted
- Date: 2026-11-15
- Item: `ui.editing.grid_nudge`
- Relates to: ADR-0149

## Decision

- `EditController` owns the `NudgeController` (ADR-0149) and `nudge()` moves by
  `nudge_.target(...)`; `FollowGrid` is the previous behaviour.
- It resets in `document_replaced()`: a session never inherits the value.
- `SessionModel` exposes `nudgeValue` and `cycleNudge()`; the toolbar shows
  `NudgeButton.qml` beside GRID.
- Command `nudge.value.next` joins the catalog and is bound in no key map.

## Consequences

No protocol, session or window format change.
