# ADR-0365: Meters repaint only when the drawn level changes

Status: Accepted (ui-engineer, 2026-12-09; plan `planning/plans/ui.render_performance.md`, F1 meter slice).

## Summary

`MeterItem::feed()` calls `update()` only when the rectangles it would draw
differ visibly from the ones last drawn: the bar or the hold marker moved by
half a device pixel or more, the over latch flipped, or the data state changed. A
meter at rest (silence, a steady tone, a held value) asks for no frame, so
an idle window stops repainting at the 60 Hz meter rate. No contract, wire
or file format changes.

## Context

`brain/research/ui-render-cost-2026-12.md` measured the idle interface at 62
frames per second and 215 to 243 % CPU on llvmpipe (40-track synthetic
session): `ShellModel::tick()` feeds every visible meter each tick and
`feed()` always ended in `update()`, and Qt Quick's OpenGL renderer repaints
the whole window for one dirty item. With the meters hidden the frames fell
97 %.

## Decision

1. `meter_visibly_differs(drawn, now, h)` in `meter_model.h` (no Qt) decides
   from the *last drawn* state, not the last fed one, so a slow fall
   accumulates to the half-pixel threshold and is drawn instead of being
   swallowed tick after tick. The threshold is half a *device* pixel at the item's own height: the
   logical 0.5 px divided by the window's devicePixelRatio (1 without a window).
2. The ballistics are always advanced; only the frame request is gated.
   A resize, `reset()`, `setNoData()` and `clearOver()` always repaint.
3. `MeterItem::repaints()` counts the frames a meter asked for, so tests say
   "idle asks for none" by events (`test_ui_meter_repaint`), never by time.
4. Every meter, plug-in meters in level mode included, goes through
   `feed()`, so no second path needed the change.

## Consequences

A meter with a moving signal still repaints every tick, as before; the floor
for playback with live material stays one frame per tick, and the lever there
is the cost of the frame. A meter never shows a stale level: the drawn state
differs from the true one by under half a pixel.

## Measured (llvmpipe, container, 40-track synthetic session, 20 s idle)

| | frames | fps | CPU % of a core |
|---|---|---|---|
| before (`brain/research/ui-render-cost-2026-12.md`) | 1250 | 62.5 | 215 to 243 |
| after, idle with silent inputs | 39 | 1.95 | 10 to 11 |

The `idle` profile scenario now runs the fake engine with every input
scripted silent (`main.cpp`): the fake's default tones move every meter on
every publish, so with them the meters correctly keep repainting (1104
frames, 298 %), and that number would measure the tones, not the idle UI.
Not a GPU run.

Residual: 39 frames in 20 s, a steady 512 ms interval (about 2 Hz), still
above the plan's 5. Not identified. Ruled out by a probe build each:
the text cursor blink (flash time set to 0: still 39 frames) and the
`RecordButton.qml` 500 ms timer (never running: still 39 frames). Not the
15 Hz state refresh (66 ms) either. It is independent of the meters (the
research measured 38 frames with `--no-meters`). Next step for whoever
takes it: log what calls `QQuickItem::update()` at 2 Hz (a sink in the
tick, a C++ `QTimer`, or the fake engine's own 0.5 s publish).
