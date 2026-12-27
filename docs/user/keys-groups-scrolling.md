# Keys, groups and scrolling

Under the Pro Tools key map (`keymaps/protools.json`).

## Editing keys

| Key | Does |
|---|---|
| Delete | Edit > Clear, like Ctrl+B |
| Ctrl+E | Separate at the selection |
| Backspace | Play or stop, like Space (our own binding) |
| Ctrl+F | opens the Fades dialog |
| F | fade the selection |
| D | fade to start: from the insertion point back to the region start |
| G | fade to end: from the insertion point to the region end |

F, D and G work with **Commands Keyboard Focus**, which you turn on and off
with Ctrl+Alt+1. Without it they do nothing and the status line says so.

- **Separate** cuts at the insertion point, or at both ends of a range, on
  every selected track, as one undo step. With a whole region selected there is
  no cut inside it, and the message says to click inside the region or drag a
  range.
- **Clear** on one selected fade or crossfade clears that fade. Otherwise it
  clears the region or range. In Shuffle mode the gap closes.
- **F** needs the selection to include a region's start or end, or a cut
  between two regions. A selection running past the region's end is clipped to
  the region. A crossfade is shortened to the audio there is, and the status
  line tells you.
- **Fades dialog**: shape (Linear, Equal power, S-curve), length in ms, and for
  a crossfade the alignment (Pre, Centre, Post). Remove takes the fade away.
- D and G need the insertion point inside a region.

## Selecting and reaching

- **Several tracks**: Ctrl-click track names to pick tracks that are not next
  to each other. The range lights on each of them, and Clear, Duplicate,
  Repeat, Separate, Heal, Insert Time, Delete Time and Strip Silence act on
  all of them as one undo step.
- **Several clips**: Clip Gain changes every picked clip.
- **Shift-click** with the Selector, or on the upper half of a clip or an empty
  lane with the Smart Tool, extends the selection to that point and track.
- **Drag past the edge** of the timeline and hold: it scrolls, faster the
  further out.
- **Zoomer** (F5): drag across a stretch of time to fill the window with it,
  click to zoom in, Alt-click to zoom out.
- **Right-click a clip** for its menu: clipboard, Separate, Fades, Clip Gain,
  Group, Loop, Consolidate, Rename, Colour and Pitch.
- The Scrubber is not in this build; F9 says so.

## Groups: Ctrl+Shift

Hold **Ctrl+Shift** while you change a control on a grouped track and only
that track changes: mute, solo, arm, fader, pan, send level or mute, insert
bypass. Let go and the group follows again. A tooltip on grouped tracks says
"Ctrl+Shift: this track only".

- Under Ctrl+Shift the fader and pan have no fine adjust. Fine stays Ctrl
  alone.
- The group on/off button still switches the whole group off.
- It is a pointer modifier only. There is no keyboard form.

## Middle button and the horizontal bar

- Hold the **middle button** and drag to pan. In Mix it pans both ways; in
  Edit it pans left and right only, and the wheel keeps scrolling vertically.
  A middle click with no drag does nothing.
- Edit has a **horizontal scroll bar** under the timeline. It follows the zoom
  and hides when everything fits.

## What it does not do

- Backspace is not Delete. The Logic key map is unchanged.
- No fade key works from the Edit window while Commands Keyboard Focus is off.
