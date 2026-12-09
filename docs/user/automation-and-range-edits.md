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

## What is not here yet

Moving a range across several tracks, clip gain on a range and fades on
picked tracks follow in a later change (ADR-0363 sections 4 to 6); today they
act as before.
