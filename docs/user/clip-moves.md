# Moving clips between tracks

With the Grabber (Time) or the Smart Tool on a clip's lower half, drag the
clip up or down onto another track and let go.

| Hold | What the drop does |
|---|---|
| nothing | moves the clip; it keeps its time unless you also dragged sideways |
| Ctrl or Alt | copies it; the original stays where it was |
| Shift | keeps the time exactly, however the pointer wanders sideways |
| Ctrl and Alt together | places it freely: no copy, no grid, no catching at the mark |

- Click a ruler, or the empty part of a track, and the point stays marked by a
  line over the rulers and every track. A clip dragged near it is caught, by
  its start or, outside Grid, by the point you hold it at.
- While you drag, a line at the clip's start says its time, and a second one
  shows where you hold it.
- A small sideways wobble (under 6 pixels) on the way down does not move the
  clip in time.
- What lies under the clip on the destination is overwritten, as a paste is.
- A grouped or looped clip goes whole and stays grouped or looped.
- Automation stays on its own track: it drives that track's controls.
- The dashed outline on the destination row shows where it will land;
  "Copy" means a copy.
- One drag is one undo step.

The drop is refused, with a notice that stays until you read it, and nothing
changes when:

- the clip or the destination is a MIDI track;
- the tracks have different channel counts (mono onto stereo, for example);
- the source (for a move) or the destination is frozen;
- the edit mode is Shuffle or Spot: switch to Slip or Grid.

Tracks themselves are reordered by dragging their names, in the edit window
or the mix window; picked tracks go together.
