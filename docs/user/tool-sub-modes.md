# Trim and Grabber sub-modes

## What it is

The Trim and Grabber tools each have three modes (ADR-0376). The mode in
force shows on the tool's button: a short mark in its corner (Str, Lp, Sep,
Obj) and its name in the tooltip. The first mode of each has no mark.

| Tool | Mode | Drag does |
|---|---|---|
| Trim | Standard | moves the clip's nearer edge, as before |
| Trim | Stretch | the clip's end changes its length by an elastic ratio; the audio is stretched, not cut |
| Trim | Loop | the clip's end past itself repeats the clip; dragged back inside, the loop is taken away |
| Grab | Time | moves the clip in time, as before |
| Grab | Separate | the dragged range is cut out of the clip |
| Grab | Object | picks clips on any tracks and moves them together |

## How to choose

- Press the tool's key again: F6 F6 F6 steps Standard, Stretch, Loop; F8 F8 F8
  steps Time, Separate, Object (Ctrl+2 and Ctrl+4 do the same). The first press
  picks the tool, the next ones step it.
- Right-click the button, or hold the mouse down on it, for the list; click a
  word. A plain click on the button only picks the tool.
- `tool.trim.standard`, `tool.trim.tce`, `tool.trim.loop`, `tool.grab.time`,
  `tool.grab.separation`, `tool.grab.object` and `tool.mode.next` are the
  commands behind them; bind them in your own key map if you want a key each.

The modes are kept in the preferences file and come back at the next start.

## Stretch

Press in the right half of a clip and drag its end. The drop sends one
Elastic Audio request for that clip. The ratio must stay between 0.25 and 4;
past that, a notice that stays on screen says so and nothing is sent. The left
half is refused for the same reason: the render keeps the clip's start. It
needs an engine with the time stretcher; without it the notice says that.
The drag shows the new length; the stretched waveform appears once the engine
has rendered it.

## Loop

Drag a clip to the right: each whole length dragged adds one repeat (under
half a length adds none). To take repeats away, hold the loop by its end (the
last half of its last repeat) and drag left, one repeat per length; with none
left the clip is no longer looped. Dragging left from anywhere else does
nothing. Each is one undo step.

## Separate

Drag across a clip: the clip is cut at both ends of the range when you let go,
in one undo step, and the middle piece is selected. A range that covers the
whole clip is refused.

Or select a range first and drag from inside it: the piece is cut out and
carried along the track, one undo step. Carrying works in Slip and Grid, not on
a frozen track, and not on part of a grouped or looped clip.

## Object

Click a clip to pick it; Shift-click adds or removes another, on any track.
A clip group or loop is picked whole. Picked clips are drawn selected.
Dragging one moves them all along their tracks by the same amount, as one undo
step; they stop at the session start. If one of them is on a frozen track, none
moves. Choosing another tool or Grabber mode drops the picks. Object works in
Slip and Grid; in Shuffle and Spot it is refused with a notice.

## What it does not do

Separate and Object do not move a clip to another track; Stretch has no
left-edge mode.
