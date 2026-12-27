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
| Tab / Ctrl+Tab | cursor to the next / previous clip start or end |
| Shift+Tab / Ctrl+Shift+Tab | extend the selection to it |
| Shift+Enter / Alt+Shift+Enter | extend the selection to the session start / end |
| Ctrl+M | mute or unmute the selected clips |
| Ctrl+T | trim the clips to the selected range |
| Ctrl+Shift+E | insert silence over the range (Shuffle: open it) |
| Shift+F4 | snap to the grid in every mode; the toolbar's GRID reads SNAP |
| Ctrl+Alt+G / Ctrl+Alt+J | Group Clips / Clip Gain |
| Keypad 1, 2 | back / forward one bar |
| Keypad 5, 6 | Loop Record, QuickPunch |
| Alt+Enter | go to the end of the last clip |
| Shift+Space | play at half speed; the speed is back when it stops |
| 1 to 5 (Keyboard Focus) | zoom presets; Ctrl+Shift+F1 to F5 store them |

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
  With whole clips selected, one or several, it fades each in and out.
- **Cut, Paste, Duplicate and Repeat** do not carry automation; when there is
  some, the message says so. Cut clears it with the clips, as Clear does, when
  Automation Follows Edit is on.
- **Nudge** with nothing selected moves the cursor.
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
- **Pointer**: with the Smart Tool it shows what a press would do: select,
  trim, fade or move.
- **Markers**: drag one on the Markers ruler to move it, click to recall it.
- The Scrubber is not in this build; F9 says so.

## Warp and Follow

Right-click a clip, **Warp and Follow…**. It needs an engine with Elastic Audio.

- **Follow** compares the clip's hits with another track's, or with the grid.
  Choose the track that was played right, what counts as on time and how far to
  move, then **Find hits**. Every hit that is off is listed with its distance.
  Click a line to leave that hit as played. Hits on time never move, and
  neither does the clip's end.
- Two hits on the same reference hit are marked **doubled hit** and start
  unticked: listen before you tick one.
- **Markers** warps by hand: put the cursor on a hit, Add at cursor, then move
  it in milliseconds. **Ratio** stretches the whole clip.
- Apply renders a new file. The take is kept, and one Undo goes back.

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
