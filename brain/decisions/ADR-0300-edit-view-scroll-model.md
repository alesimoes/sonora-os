# ADR-0300: Edit view scroll model: bar bound to frames, middle-button pan

Status: Accepted (2026-11-20; plan planning/plans/ui.pan_and_hscroll.md)

No protocol, session format or engine contract change: all of it is interface
state.

## Summary
The Edit timeline is not a Flickable: its horizontal position is the frame at
the left edge (`ViewState.scroll`) and its zoom is frames per pixel. A scroll
bar for it is therefore bound to frames, not pixels, so it follows zoom. The
middle button pans both windows: the Mix strips (a Flickable) and the Edit
timeline (a view gesture on `SessionModel`).

## Decision
- `SessionModel` exposes `viewStartFrames`, `viewSpanFrames` (width times
  frames per pixel) and `viewContentFrames` = `max(session end * 1.05,
  start + span)`, all notified by `hscrollChanged` (view or content change).
  The 5 % tail is what zoom-to-fit leaves; content is never smaller than what
  is shown, so recording past the end keeps a sane thumb.
- `scrollToFrame(frame)` clamps at 0 and has no upper clamp, as the wheel has
  none. `panBy(dxPx, dyPx)` wraps `EditController::scroll_by`.
- `EditHScrollBar.qml` sits under the timeline (not under the track headers),
  looks and acts like the Mix `StripScrollBar`, and hides when content fits.
- The middle-button `DragHandler` is never a child of a Flickable's content
  (that moves with the scroll and corrupts the drag delta) and measures the
  drag in scene coordinates; it takes the press over any control under it
  (`CanTakeOverFromAnything`). In Edit it is horizontal only; the wheel keeps
  vertical. In Mix it keeps both axes (a window shorter than a strip).
- A middle click without a drag does nothing.

## Consequences
One new notify signal on `SessionModel`; two QML items; no change to
`ViewState`. The bar and the pan share `scrollToFrame`/`panBy`, so keyboard,
wheel, bar and pan always agree on one view.

Amended by ADR-0374: Zoom In/Out anchor on the centre by default; the Zoomer no longer clamps at the session end.
