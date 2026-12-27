# Automation Dip and range edits

## Volume automation rides on the fader

A track's Volume lane is an offset in dB on its fader (ADR-0373). The fader
is the track's base level in every automation mode: move it and the whole
ride moves with it, by the same dB. An empty lane, or a stretch with no
points, plays the track at its fader; before the first point and after the
last the lane holds that point's offset.

- The lane is drawn with 0 dB, "at the fader", on the centre line, +12 dB at
  the top and -24 dB just above the bottom row (below that, silence). A
  dashed line marks where the base sits ("base -9.0 dB"). A picked point
  reads "+2.3 dB (-6.7 dB)": the offset, then the level it plays.
- In Read the fader cap stays where you put it; a small tick beside it, and
  the readout, show the level the lane plays now.
- Touch and Latch record your fader movement as an offset on the lane's
  value where you touched; Write starts from the lane's offset where the
  pass began rolling, not from the bare fader. A touch that does not move
  writes no change. Trim and Write/Trim add the movement
  to the lane that is already there, keeping its shape. There is no separate
  Volume Trim lane any more.
- Off ignores the lane: the track plays at its fader.
- A fader at -inf is silence in every mode, whatever the lane says. Raise
  it from -inf while stopped or in Read: a ride in Touch, Latch or Write
  from -inf records nothing.
- Pan, mute, sends and plug-in parameters are still absolute values.

Sessions saved by older versions are converted when they open and sound the
same. One case cannot: a track that played a volume lane with its fader
at -inf gets its fader raised to the lane's loudest point; the load report
says so, and if you later set that track to Off it plays at that level
instead of silence. Aux returns, the Master and tracks in Off or Write keep
their -inf fader and stay silent.

## What it is

Automation Dip lowers (or raises) the volume of every track a time range
covers by a number of dB, and writes it into each track's automation in one
step. It is relative: the volume rides already on the lanes are kept, and
the dip is added on top of them (ADR-0363).

## How to use it

1. Select a time range with the Selector, across the tracks you want
   (drag down over several tracks, or Ctrl-click track names to pick tracks
   that are not next to each other, then set the range).
2. Press Ctrl+Shift+D (or Ctrl+Alt+D where the desktop does not take it), or Edit > Automation > Automation Dip.
3. In the dialog set:

| Field | Range | Default | Does |
|---|---|---|---|
| Change (dB) | -48 to 48 | -3 | negative lowers, positive raises |
| Ramp in (ms) | 0 or more | 50 | the fall from the old level to the dip |
| Ramp out (ms) | 0 or more | 50 | the climb back |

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
- a value reached the lane's limit (an offset of -168 or +168 dB), so the
  dip is smaller there;
- a selected track is a MIDI track: it has no volume lane and is left alone.

## Limits and refusals

Nothing is changed, and the reason is shown, when:

- there is no time range, or it only covers MIDI tracks;
- the change is beyond 48 dB either way, or a ramp is negative;
- more than 256 tracks are selected (one undo step holds at most 256 edits);
- a lane would pass 65 536 breakpoints.

## Clear a lane

Each lane header has a Clear button: it removes every breakpoint of that lane
in one step, whatever is selected (Delete or Ctrl+B still clears only the
selected point or range). Undo brings the points back. With no breakpoints the
parameter plays its own static value again (the track at its fader, or the
pan, as the session holds them), in every mode, Read included. The button is dimmed on
an empty lane. Edit > Clear All Automation on Track clears the track's lanes
in one step. In Touch, Latch, Write, Trim or Write/Trim a lane cannot be
cleared while the transport rolls: stop first.

## Lane scale

An automation lane shows a window of values, not the whole fader. A Volume
lane opens on +-6 dB around its value at the insertion point,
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

### The clip gain line

Every clip shows its gain as a line with the value in dB. With the Smart Tool
or the Grabber, drag the line up or down: the whole clip changes, or every
picked clip. With a time range selected, a drag inside it changes that part
alone. **Ctrl** is finer, and one drag is one undo step. Tracks lower than
about 60 px draw the line but have no room to drag it. **Edit > Clip > Clip
Gain Line on Clips** hides it.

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

## Move a range to another track

A piece of a track can go to another track at exactly the same time
(ADR-0368). Select x..y on track 3, then:

- **Drag** inside the range (Smart Tool lower half, or the Grabber) down one
  row. A dashed outline shows where it lands. Hold **Shift** to keep the
  time exact even if the hand wobbles sideways; without Shift a sideways move
  under 6 px is ignored, past it the range also moves in time by the grid.
  Hold **Alt** to copy instead of move ("Copy" shows on the outline).
- **Keys**: Alt+Shift+Down / Alt+Shift+Up move the range one track down or
  up. Edit > Clip > Copy Range to Track Below / Above copies it.
- **Cut, Down, Paste**: the Down and Up arrows now carry the time range to
  the next track, so Paste lands at x on the new track.

A click without dragging on a clip inside a one-track range selects that
clip, as it always did; on a range over several tracks the range stays.
Hidden tracks are stepped over: "one track down" is the next track you can
see.

Regions that cross x or y are split there; only the inside part goes. What
the destination had in x..y is replaced. Several picked tracks move by the
same number of rows. It is one Undo step for every track touched.

It is refused, with the reason held on screen and nothing changed, when the
destination is past the first or last visible track, is a MIDI track, is frozen
(or, for a move, the source is), or
has a different channel count (a stereo piece onto a mono track and the
reverse); in Shuffle and Spot; and when it would be larger than one edit can
hold. Automation stays on the source track: its lanes drive that track's
controls, and a note names the lanes that had points in the range.

## Known limits

- Nudge and drag do not take a clip group's other members along when the
  range covers only part of the group.
- While dragging, only the region under the pointer is drawn moving; the
  drop moves every selected track.
