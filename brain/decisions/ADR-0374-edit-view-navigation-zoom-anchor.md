# ADR-0374: Edit view navigation: zoom anchor policy and view-change provenance

Status: Accepted (ui-engineer, 2026-12-12; plan `planning/plans/editor-navigation-zoom.md`).
Amends ADR-0300 (edit view scroll model) by reference.

## Summary

Zoom In/Out (keys, menu, toolbar) hold the centre of the track area still by
default; a Preference "Zoom anchors on" (Centre | Selection or playhead)
keeps the older anchor as a choice. Ctrl+wheel and the Zoomer keep the pixel
under the pointer. Every write of `ViewState::scroll`/`scroll_y` goes through
`EditController::set_scroll`/`set_scroll_y` with a `ViewCause`, so a view that
moves says why (`view_log()`, tests only). The Zoomer no longer clamps the
window to the session end. A locate that moved the view holds the playhead
follow for the stale snapshot, and a resize returns the lanes to where the
operator had them. Interface state only: no engine, protocol or file change.

## Context

Owner report 2026-12-12: zooming must keep the middle of the screen centred,
and clicks sometimes jump the view to the centre. Reading the code found:
`zoom_in/out` anchored on the insertion point when on screen (so the middle
slid); the Zoomer's `fit_time` clamped the window to `[0, session_frames]`
and shrank the zoom when the span passed the session, which moved the frame
off the pointer near or past the end; a marker recall or locate that revealed
an off-screen frame was undone by the playhead follow reading a snapshot a
tick behind; a viewport squeezed for a layout pass and given back left
`scroll_y` clamped to 0.

## Decision

1. Anchor. `zoom_anchor_x` (edit_zoom_anchor.cpp): Centre is `width / 2`.
   SelectionOrPlayhead is the playhead while rolling, else the middle of a
   range, else the insertion point, when on screen, else the centre.
   Setting key `zoom_anchor` in preferences.json (version 6), default Centre.
2. The scroll floors at 0, as ADR-0300: near the session start zooming out
   cannot keep the centre; the left edge pins and nothing is hidden.
3. Provenance. `ViewCause { Zoom, Wheel, Pan, Follow, Reveal, MarkerRecall,
   ViewTool, Resize, Row, Fit, Clamp, Reset }`; the only writers are
   `set_scroll`, `set_scroll_y`. A click is no cause: press/release/double
   click in any tool, mode or transport state leaves the scroll as it was
   (test `ui_edit_click_scroll`).
4. Zoomer. `edit_tools::fit_time` floors the start at 0 and enforces
   `min_fpp`/`max_fpp` (one minute of frames per pixel, as the wheel); it no
   longer clamps at the session end or shrinks the zoom.
5. Follow hold. A `reveal` while rolling holds `follow()` for up to 30
   transport ticks (cleared when the playhead is on screen or the transport
   stops); counted in ticks, never time. A marker's stored view recalled
   while rolling holds it too.
6. Resize. `scroll_y` the operator asked for is kept apart from the clamped
   one; a resize clamps for display and returns to it when the room is back.
   A write that moves nothing does not touch it (a session open resets it).
   `set_track_height` keeps one row where it is: the selected one while it is
   on screen, else the top visible row.

## Consequences

Keys and buttons feel the same for every cursor position. An operator who
liked the cursor anchor sets the preference. Follow-playhead stays a page
follow (10 % in); a continuous centred follow is a separate item.
