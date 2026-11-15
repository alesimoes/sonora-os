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

## Status note (2026-11-15)

The wiring is on main (`NudgeController`, `nudge.value.next`, `NudgeButton`,
`EditController` ownership, prefs). The test `test_ui_nudge_value`
(`ui/qt/tests/test_nudge_value.cpp`, ctest `ui_nudge_value`) is registered in
`ui/qt/CMakeLists.txt` beside `ui_meter_model`, so the `ui` label covers it;
its commented stanza was removed. No behaviour change.
