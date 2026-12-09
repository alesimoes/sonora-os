# ADR-0364: Automation lane vertical scale, snap and drag layer

Status: Proposed (architect, 2026-12-09; plan `planning/plans/ui.automation_lane_scale.md`). Accepted when the feature PR lands with the code.

## Summary

An automation lane shows a selectable **vertical window** instead of always
the full fader taper: `±3`, `±6` (default), `±12`, `±24 dB`, `Fit` (the
lane's points in view plus a 1 dB margin) and `Full` (today's taper view).
Inside a window the mapping is **linear in dB**, gridlines fall every 1, 3 or
6 dB depending on the pixels per dB, and dragged or drawn values snap to
0.5 dB (windows up to ±6) or 1 dB (wider), with Ctrl held for free values.
A numeric read-out follows the pointer while dragging. The window is a
UI-only view state held per (track, lane) by `EditController`; it is not in
the session file and changes no contract, wire or format. During a drag
only the dragged lane is redrawn, in its own scene-graph layer of
`TimelineItem`; the content layer is rebuilt once on release.

## Context

`lane_position()` (`ui/qt/src/automation_edit.h`) maps Volume and Volume
Trim through the fader taper (`fader_taper.h`) over the full fader range,
`-inf..+12 dB`, into a lane of `autolane_height` pixels. At a common lane
height one pixel is well over 1 dB near unity, so the owner cannot place 1,
2 or 3 dB. Every point move marks `TimelineItem` content dirty, which
rebuilds every lane, region and waveform column of the visible timeline
(`timeline_scene.cpp`, `scene_item.h`): dragging feels slow. ADR-0027 owns
the lane editing model; ADR-0363 adds `automation.dip`, which this ADR does
not touch.

## Decision

1. **Pure mapping** in a new UI header `ui/qt/src/lane_scale.h` (no Qt):
   `struct LaneScale { Span span; float centre_db; }` with
   `Span = {Db3, Db6, Db12, Db24, Fit, Full}`; `position(value)`,
   `value(position)`, `gridlines(px_height)` (step 1/3/6 dB chosen so lines
   stay at least 6 px apart), `snap(value, free)` and `fit(points)`.
   `Full` delegates to today's `lane_position()/lane_value()` unchanged.
   Pan uses spans of 25/50/100 % with the same type; plugin lanes are not
   disclosed yet and get `Full` when they are.
2. **Centre.** A window opens centred on the lane value at the edit cursor,
   rounded to 1 dB (0 dB for Volume Trim with no points). Shift+wheel over
   the lane scrolls the centre in 1 dB steps; points outside the window draw
   pinned to the edge with a small out-of-range tick, and are never moved by
   the view.
3. **Where it lives.** `EditController` holds a
   `std::map<std::pair<Id,int>, LaneScale>`; `autolane_y()` and
   `autolane_position()` take the lane's scale. Not persisted in v1: each
   session opens at `±6`. No `session.json` field, no protocol bump.
4. **Input.** Lane header gets a scale menu (the spans); Alt+wheel over a
   lane zooms span in/out; keymap commands `automation.lane_zoom_in`,
   `automation.lane_zoom_out`, `automation.lane_fit` (bindings chosen by the
   keymap conflict test; menu-only if all candidates clash).
   Snap is on by default; Ctrl during a drag or pencil stroke = free, as the
   Pro Tools fine-adjust modifier.
5. **Drag layer.** `TimelineItem` gains a third node layer, `drag_lane`,
   between content and overlay. While a breakpoint drag or pencil stroke is
   live, the lane being edited is hidden from the content layer and drawn
   alone in `drag_lane` from a preview of the points (the pure functions of
   `automation_edit.h`); content is marked dirty only on release, when the
   one `EditAutomation` is applied. The read-out label belongs to the same
   layer.

## Rationale

The cost later is precision and speed in the one editing task the owner
named; the fix that costs least is a view transform plus a smaller redraw,
both in the UI. Linear dB inside a window is what the eye reads as "1 dB
per line"; the taper stays available as `Full` so nothing seen today is lost.
Keeping the window out of the session avoids a format bump and a migration
for a view preference; persistence can come later as UI settings.

## Consequences

- `autolane_y()/autolane_position()` change signature; callers in
  `timeline_scene.cpp` and `edit_automation.cpp` follow. Both files are near
  or over 500 lines: the autolane drawing is split out first in a refactor PR.
- A point dragged with snap lands on 0.5/1 dB values; existing points are not
  re-quantised.
- The automation dip (ADR-0363) writes values independent of the view.
- One more scene-graph layer: a few hundred vertices at most.

## Alternatives rejected

- **Taller lanes only.** Costs screen space for every lane and still maps
  1 dB to a pixel or two near unity on the taper; does not give gridlines or
  snap.
- **Persist the window in the session file.** A format bump and migration for
  a view preference; rejected until the owner asks for it.
- **Keep the taper and only add snap.** Snap to 1 dB on a scale where 1 dB is
  under a pixel is invisible; the owner still cannot see what he set.
- **Redraw through a QML Canvas over the timeline.** Canvas repaints into an
  image on the GUI thread; the rest of the timeline is scene-graph nodes
  (ADR-0006). A node layer is the cheaper and consistent path.

## Unverified

- That a single-lane layer brings a drag under one frame (16.7 ms) on the
  target GPU; measured by the plan's QA with `--measure` and
  `QSG_RENDER_TIMING=1` on a 40-track synthetic session (researcher, with the
  render-performance investigation, `planning/plans/ui.render_performance.md`).
- Alt+wheel and Shift+wheel not already bound on the timeline: the keymap
  conflict test and a grep of `edit_gestures.cpp` decide.
