# ADR-0418: Editing a marker's start and end

## Summary

A new model operation `SetMarkerRange{marker, position, length}` sets both
ends of a marker in one undo step (`length` 0 is a point marker). Protocol
134. `MoveMarker` stays as it is. The session format does not change: a
marker's `length` is already saved.

## Why a new operation

No operation could change a marker's length. Removing and adding it again
needs a new id (`AddMarker` takes only fresh ones), which loses the view
stored with the marker (ADR-0137). An optional `length` on `MoveMarker`
would be refused by nothing: an older peer must refuse what it cannot do,
and it refuses an unknown kind.

## The interface

- Recalling a marker (ruler, Memory Locations, keypad) selects its range;
  a point marker selects up to the next marker, or the session's end. This
  departs from Pro Tools, where a point location only moves the cursor:
  the owner asked to play a marker's section.
- While that selection stands, the marker is "picked": it is highlighted
  and Delete (`edit.clear`) removes the marker, never the audio. Any other
  selection or a press in a track releases it. Removing the picked marker
  collapses the range, so a second Delete clears nothing.
- Start and end: drag the lower edges of the range on the ruler, the
  marker menu's "from Selection" rows, or typing in Memory Locations.
