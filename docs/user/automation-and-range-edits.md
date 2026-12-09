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
