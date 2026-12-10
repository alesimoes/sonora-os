# Automation Dip and range edits

## What it is

Automation Dip lowers (or raises) the volume of every track a time range
covers by a number of dB, and writes it into each track's automation in one
step. It is relative: the volume rides already on the lanes are kept, and
the dip is added on top of them (ADR-0363).

## How to use it

1. Select a time range with the Selector, across the tracks you want
   (drag down over several tracks, or Ctrl-click track names to pick tracks
   that are not next to each other, then set the range).
2. Press Ctrl+Alt+D, or Edit > Automation > Automation Dip.
3. In the dialog set:

| Field | Range | Default | Does |
|---|---|---|---|
| Change (dB) | -48 to 48 | -3 | negative lowers, positive raises |
| Ramp in (ms) | 0 or more | 50 | the fall from the old level to the dip |
| Ramp out (ms) | 0 or more | 50 | the climb back |
| Lane | Volume, Volume Trim | Volume | which lane receives the dip |

4. Apply. One Ctrl+Z puts every track back.

Edit > Automation > Repeat Automation Dip applies the last values to the
current range. The dialog opens on the last values; a new session starts again
at the defaults.

The command also takes its values as an argument, for key maps and scripts:
`automation.dip` with `db=-4;in=50;out=50;lane=volume` applies at once.
`db` is required; the others keep the last values.

## What it writes

- Outside the range nothing changes.
- Inside, each track's lane is the old curve plus the dip: a ride at -2 dB
  that falls to -8 dB, dipped by 4 dB, plays -6 dB falling to -12 dB.
- The ramps are straight lines in dB. With a ramp of 0 ms the dip steps in
  or out at the edge of the range. If both ramps together are longer than
  the range they shrink in proportion and the dip peaks where they meet.
- A track with no volume lane starts from its fader position, so the lane it
  gets holds the fader's level outside the dip.
- The lanes do not need to be shown or selected.

## What it tells you

A notice stays on screen (it does not fade like the status line) when:

- a track is in Off mode: the dip is written but will not play until the
  track's automation mode is Read or another playing mode. Sonora does not
  change the mode for you;
- a value reached the lane's limit (-144 dB or +24 dB for Volume, -60 to
  +12 dB for Volume Trim), so the dip is smaller there;
- a selected track is a MIDI track: it has no volume lane and is left alone.

## Limits and refusals

Nothing is changed, and the reason is shown, when:

- there is no time range, or it only covers MIDI tracks;
- the change is beyond 48 dB either way, or a ramp is negative;
- more than 256 tracks are selected (one undo step holds at most 256 edits);
- a lane would pass 65 536 breakpoints.

## Lane scale

An automation lane shows a window of values, not the whole fader. A Volume or
Volume Trim lane opens on +-6 dB around its value at the insertion point,
rounded to 1 dB; Pan opens on the whole range. Inside the window the lane is
linear in dB, so one gridline is one step you can read. This is only how the
lane is drawn: nothing is written to the session, and the window is forgotten
when the session closes (each session opens at +-6 dB again).

- **Choose the window.** The button on the lane's header, or a right-click on
  the lane, offers +-3, +-6, +-12 and +-24 dB, **Fit** (the lane's breakpoints
  plus 1 dB each side) and **Full** (the fader's own curve, as the lane looked
  before this change). Pan offers +-25 %, +-50 % and +-100 %.
- **Gridlines.** A line each 1 dB, 3 dB or 6 dB, whichever is the smallest that
  keeps the lines 6 pixels apart; the 3 dB lines carry their value and the
  0 dB line is stronger. Make the track rows taller to see the 1 dB lines.
  Full has no gridlines.
- **Snap.** A breakpoint you add or drag lands on a 0.5 dB step in a window up to
  +-6 dB and on 1 dB in a wider one (Pan: 1 %). Hold **Ctrl** for a free value.
  The value is shown beside the pointer while you drag.
- **Wheel.** **Alt + wheel** over a lane zooms its window in and out;
  **Shift + wheel** moves its centre by 1 dB. Elsewhere the wheel scrolls and
  zooms as before.
- **Keys.** `automation.lane_zoom_in`, `automation.lane_zoom_out` and
  `automation.lane_fit` act on the selected lane (the Event List's lane when
  only a track is selected): Ctrl+Alt+Shift+5, 6 and 7 in both key maps.
  With no lane to act on they refuse, with a notice that stays until dismissed.
- **Values outside the window.** A breakpoint above or below the window is
  drawn pinned to the edge with a small tick on the outer side. It is never
  moved by changing the view and cannot be picked up from the edge; widen the
  window (or use Fit) to reach it.
- **The curve stays true.** Fit ignores silence (-144 dB, shown as -inf) so a fade
  to nothing does not stretch the window over 144 dB.

While a breakpoint or a Pencil stroke is in the hand only that lane is redrawn;
the rest of the timeline is rebuilt once, when you let go (ADR-0364).

### Lane scale: not here yet

The window is not saved with the session, and plugin lanes are not disclosed
yet.

## Range edits on several tracks

With a time range selected across tracks (a run, or tracks picked with
Ctrl-click) and no single region selected, these edits act on every
selected track at once, as one step that one Ctrl+Z takes back.

### Nudge and drag the range

- Nudge (numeric keypad + and -, or the nudge commands) moves everything
  inside the range by the nudge value, on every selected track, and the
  range moves with it.
- With the Grabber, or the Smart Tool's lower half, drag a region inside the
  range: the drop moves the whole range on every selected track by the same
  distance, so the tracks stay aligned. A drag that starts outside the range,
  or a range on one track, moves just that region, as before.
- A region the range only partly covers is cut at the range's edge, and only
  the part inside moves. Where a moved part lands on other audio, that audio
  is overwritten, as a region drag in Slip does.
- With Automation Follows Edit on, each track's automation inside the range
  moves too.
- Works in Slip and Grid. In Shuffle and Spot it is refused with a message
  and nothing moves: a range moved over its neighbours is not what those
  modes promise.
- MIDI tracks in the selection are left alone; a notice that stays on
  screen names them.

### Clip gain on a range

- Clip gain up and down (and the Clip Gain dialog) change only what lies
  inside the range, on every selected track.
- A region wholly inside the range takes the change on its own clip gain.
- A region the range cuts gets it on its clip gain line, inside the range
  only, with a 5 ms ramp at each cut so the step does not click. The audio
  outside the range plays as before.
- The dialog opens at 0 dB and sets the level: whole regions become that
  level, cut regions play that level (plus their own line) inside the range.
- A value that reaches the clip gain limit (-144 dB to +24 dB) is held there;
  a notice says how many regions it touched.

### Fades, cut, copy and paste

Fades, Cut, Copy and Paste on a range reach the same tracks as the rest:
picked tracks that are not next to each other are cut or copied together,
one clipboard lane each, and a one-track clipboard pastes into every picked
track.

## Known limits

- Nudge and drag do not take a clip group's other members along when the
  range covers only part of the group.
- While dragging, only the region under the pointer is drawn moving; the
  drop moves every selected track.
