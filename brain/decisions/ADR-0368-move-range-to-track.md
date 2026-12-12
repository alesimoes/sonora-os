# ADR-0368: Move or copy a time range to another track

Status: Accepted (ui-engineer, 2026-12-12; plan `planning/plans/move-range-to-track.md`).
Amends ADR-0363 section 4 by reference.

## Summary

A time range x..y selected on one or more tracks moves (or, with Alt, is
copied) to the tracks a whole number of rows above or below, at the same
x..y, as one Compound and one undo step. Three routes reach it: a body drag
inside the range that ends on another row (Shift locks it to vertical, a
6 px dead zone keeps the time exact without Shift), the commands
`edit.move_range_down/up` and `edit.copy_range_down/up`, and Cut, Down
arrow, Paste, now that `track.select_next/previous` keep a time range.
Regions straddling x or y are split there and only the inside part goes; the
destination's material in the range is overwritten. Automation stays on the
source track. The four command ids are Interface-domain catalog additions:
no protocol bump (precedent: `automation.dip`, ADR-0363), no model
operation, no session format change.

## Context

The owner could not move a piece of track 3 at x..y onto track 4 at x..y.
No gesture changed a range's track (`MoveRegion` is per playlist,
`shift_range` takes only a time delta), and the Cut + Paste route lost the
time: selecting another track collapsed the range to the insertion point, so
the paste landed wherever the cursor was.

## Decision

1. `EditController::transfer_range(row_offset, time_delta, copy, why)`
   (`ui/qt/src/edit_range_transfer.cpp`) is the one path for the drag and
   the commands. It builds its members from existing helpers over the
   starting snapshot: `copy_range` per source track, one `clear_range` per
   playlist touched, then `paste_clip` with no second clear.
2. A track that is both a source and a destination (3,4 -> 4,5) is cleared
   once over the union of its two spans. When those spans do not meet (a
   diagonal move further than the range is long on interleaved tracks) the
   edit is refused whole: two clears planned over one stale playlist would
   name regions the first one removed (refined by 10).
3. Refused whole, with the reason held and nothing changed: no range,
   Shuffle or Spot (the range lands over neighbours), no movement, a
   destination past the first or last track, a MIDI destination, a frozen
   destination (`Playlist::freeze`), a channel mismatch (`paste_problem`:
   stereo onto mono and the reverse, no down-mix), more than
   `kMaxCompoundMembers` members. MIDI source tracks are left alone with the
   ADR-0363 notice.
4. Automation stays on the source track: its parameters belong to that
   track. The lanes that had points in the moved range are named in a held
   notice. Follow-edit still applies only to a same-track time move.
5. After the edit the selection is x'..y' on the destination tracks.
6. `track.select_next/previous` keep a time range (not a region's bounds)
   when they move the selection; a click on a lane still starts a new
   selection.
7. ADR-0363 section 4 amended: a range on ONE track now also arms the range
   body drag, so a single-track body drag inside a range moves only the
   inside part, as a multi-track one already did. A click without movement
   on a clip inside a one-track range still picks the clip (the old
   behaviour); on several tracks it keeps the range (ADR-0363).
9. Rows are counted over visible tracks: a hidden track between source and
   destination is stepped over, as `track.select_next` does, never
   overwritten unseen; a destination past the last visible track is refused.
   A frozen source is refused on a move (its playlist would be emptied), and
   allowed on a copy.
10. A playlist that is both a source and a destination is cleared over the
   union of the two spans when they meet, and over each span alone when they
   do not and no region reaches into both; otherwise the edit is refused.
8. Keys: `alt+shift+down/up` bind `edit.move_range_down/up` in
   `protools.json` and `logic.json`, `"origin": "sonora"`; the copy
   variants are on Edit > Clip and the Alt drag, unbound.

## Rationale

The members are exactly those Cut and Paste already produce and test, so
fades cut at the edges, crossfades and source offsets behave as the
operator knows them. One Compound keeps Undo honest across both tracks.

## Consequences

- No engine, wire, model or session format change; the RT path is untouched.
- The single-track range drag (7) changes a behaviour: it used to move the
  whole region under the pointer.

## Alternatives rejected

- A model planner (as `range_shift.h`): cleaner for an agent or MCP caller,
  but nothing needs it yet; a later refactor-only PR can move the planning
  there.
- Down-mixing a stereo piece onto a mono track: a silent change of the
  material; refused instead.

## Unverified

- Whether Pro Tools' Up/Down arrow keeps the timeline selection when the
  track changes, and whether Shift constrains a Grabber drag to one axis
  (Avid Shortcuts Guide, Edit Selection and Grabber chapters not read).
- Whether Logic's Marquee drag carries the selection across tracks.
- Until read, the bindings are ours (`origin: sonora`); the keymap schema
  does not allow `verified: false` on an `origin: sonora` binding.
