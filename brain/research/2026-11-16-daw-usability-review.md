# DAW usability review, 2026-11-16

Reviewer: visual-designer. Scope: Edit, Mix, I/O Setup, New Tracks, Bounce,
plug-in inserts, plug-in manager, Preferences, top toolbar, Transport panel.
Baseline: commit 45998168 (`local/try-novidades`), native `sonora-ui`, demo
engine, 1440x900 captures (not committed: `docs/images/sonora-ui-*.png` is
ignored). Scenes viewed: edit, edit-new-tracks, edit-new-tracks-rows,
edit-out-hardware, edit-delete-tracks-confirm, mix, mix-sends, mix-views-expanded,
mix-out-hardware, mix-panel, mix-plugin-manager, io-setup, bounce, preferences,
transport-modes. Judged against the Pro Tools workflow and Logic-level polish
(`.claude/rules/design-faceplates.md`). "Pro Tools" appears only as the workflow
reference the owner named.

Unverified: real DPI and scaling, font metrics on the kiosk image, behaviour with
a real UMC1820 port list (every screen ran on the built-in fake engine), live
interaction (hover, tooltips, drag). Everything is from still frames and scene
names, so an item called "missing" may exist behind a menu I could not open.
Grades: S = a few lines, M = one module, L = several modules.

## Findings, ranked by impact

### 1. Input and Output look the same on the Edit track header (Edit) - M
- Wrong: the header shows `-> 1` (input) and `-> Drums` / `-> 1-2` (output) with
  the same arrow glyph, side by side. Nothing says which is In and which is Out.
  Input is a bare number, output a name or pair. The complaint "Output, Bus, Aux
  Input, Send and Main must stay distinct" starts here.
- Pro Tools: Input and Output selectors are separate and labelled; paths read
  `In 1`, `Out 1-2`, or a bus name.
- Fix: text prefixes instead of one glyph: `In 1`, `Out 1-2`. Bus outputs use a
  bus chip colour (token `bus`), Main a `main` chip, hardware the plain chip. One
  chip component shared with the Mix strip.

### 2. Main output reads "Out 1" and "Out 1-2" on the same strip (Mix) - S
- Wrong: the master strip shows a greyed `Out 1-2` above the inserts and `Out 1`
  under them. Every track says `Out 1-2`. A stereo Main reading as a mono Out 1
  is exactly the numbering confusion the owner reported.
- Pro Tools: the Main fader shows its real path, `Out 1-2`, once, at the bottom,
  and the strip is coloured differently from tracks.
- Fix: one output selector on the master, at the bottom, showing `Out 1-2`;
  remove the ghost label above.

### 3. Hardware output menu does not use Pro Tools numbering and is clipped (Mix, Edit output menu) - S
- Wrong: the menu lists `Hardware  Line Out 1` and `Hardware stereo  Line Out 1 +
  Line Out 2`: device port names replace `Out 1`, `Out 1-2`. Master, Verb, Delay,
  Drums and hardware share one flat list without headings. The last row is cut
  with no scrollbar. In `edit-out-hardware` a missing output shows `Out 16
  (missing)` only in a banner; the chip itself shows `->1...ng)`.
- Pro Tools: Out 1-2 (Stereo) first, then mono paths, then buses, grouped.
- Fix: our names (`Out 1-2`, `Out 3-4`, mono `Out 1`) with the device port name
  as small secondary text. Headings: Main, Hardware outputs, Buses, Aux inputs.
  Scroll with a visible bar and arrow keys. A missing path shows a warning chip
  (`Out 16 !`) in the strip.

### 4. Track names are truncated in the Edit header (Edit) - M
- Wrong: `Bass ...`, `Hi-...`, `...`; when the output chip grows (I/O Setup and
  out-hardware scenes) the name drops to `...`. The name shares one row with an
  input chip, an output chip, a menu and a play arrow. Repeats the "labels
  truncated" complaint.
- Pro Tools: the name has its own row; selectors are on the next row.
- Fix: two-row header: full-width name row (double click to edit), controls row.
  Chips elide in the middle with a tooltip; the name never gets less than ten
  characters. Track height Small/Medium/Large; Small keeps a one-row header.

### 5. No mono/stereo or track-kind marker (Edit, Mix) - M
- Wrong: nothing shows whether a track is mono, stereo, aux, bus or master. New
  Tracks can create stereo tracks, but the result is not visible afterwards: one
  waveform lane, same meter, same header.
- Pro Tools: width and kind show in the name area, stereo waveforms have two
  lanes, stereo meters have two bars.
- Fix: a 16 px width badge (`M` / `S`) and a kind icon left of the name, same
  tokens in both windows; meters follow the width; stereo waveform in two lanes
  from Medium height.

### 6. Mix strip does not separate Inputs, Inserts, Sends, Output (Mix) - M
- Wrong: input, pan, R/I/S/M, automation, five inserts (A-E), delay, five sends
  and output stack in one column with the same weight. Inserts and sends are both
  rows of A-E letters. Empty slots show a faint letter instead of a clear empty
  state. This is the cluttered feel the owner described.
- Pro Tools: Inserts and Sends are separate labelled sections; a pre/post fader
  divider sits under the inserts; a send shows destination name and a level bar.
- Fix: 9 px caps section headers in `text.dim`, 1 px dividers, send slot = name
  plus thin level bar, insert slot = name plus active dot, empty slots blank
  (letter on hover only), pre/post marker between insert E and the fader.

### 7. Bus, Aux Input and Send are not distinct destinations (Mix sends, send chooser) - M
- Wrong: the send chooser and the output menu list `Verb`, `Delay`, `Drums`
  without saying bus or aux. The send popup carries `PRE`, `M`, `FMP`; `FMP` is
  unexplained. The popup is clipped under the master strip at the right edge.
- Pro Tools: Aux Inputs are strips with their own kind and colour; sends go to
  buses by name; the output button names the bus path.
- Fix: Aux Input and Bus strips get a header band and kind badge, shown grouped
  to the right of tracks; the chooser has headings Buses and Aux Inputs; spell out
  `FMP` ("Follow main pan") in text or tooltip; popups flip to stay inside the window.

### 8. Toolbar is dense, unlabelled and collides on the right (toolbar) - M
- Wrong: about 20 icon buttons with no text, all the same weight; the counter is
  cut to `BARS|B...`; in `transport-modes` the Nudge label overlaps `Take 1`. The
  edit-mode and tool glyphs between x=750 and x=1060 are hard to tell apart.
- Pro Tools: Edit modes are text buttons (Shuffle, Slip, Spot, Grid), Tools are a
  separate group, Counters and Grid/Nudge show values.
- Fix: clusters with 12 px gaps; Edit modes as text buttons; fixed 150 px counter
  that shows the whole position; the right cluster (Grid, Nudge, Take, overflow)
  has reserved width so labels cannot overlap; tooltips with the key on every icon.

### 9. Edit header has no fader, pan, inserts or sends view (Edit) - L
- Wrong: header offers R I S M, `Read` and a number (`-2.0`). Volume cannot be
  dragged, pan, inserts and sends are not shown, so the engineer goes to Mix for
  everything.
- Pro Tools: the Edit window can show I/O, Inserts, Sends and a mini fader per
  track, toggled from a menu.
- Fix: header view toggles (I/O, Inserts, Sends, Fader) from the track-list menu,
  shown at Large height; reuse the Mix `Views` chips.

### 10. New Tracks: weak labels and an unexplained disabled row (New Tracks) - M
- Wrong: column headings (Count, Width, Type, Input, Output, Name) are small and
  dim; the `On` toggle has no label of its own (the sentence beside it carries the
  meaning); the Aux row greys Width and Output without a reason; the `+` and `-`
  buttons are about 18 px; the dialog covers the track list.
- Pro Tools: one sentence-like row: Create N new Mono/Stereo Audio/Aux track(s).
- Fix: `Track name` placeholder; toggle labelled `Assign inputs automatically`;
  Aux rows show Output (default `Main`); tooltip for each greyed field; Enter
  creates, Esc cancels; 28 px targets.

### 11. I/O Setup is one flat list (I/O Setup) - L
- Wrong: Inputs (18), Track Inputs and Outputs (10) on one page; Outputs are
  below the fold at 900 px; no Bus or Main page; no way to make a stereo path
  from two ports; the Talkback row ends in `not connected: the interfa...`.
- Pro Tools: tabs Input, Output, Bus, Insert; paths are mono or stereo; a
  default output.
- Fix: tabs Input, Output, Bus, Main; stereo path from two mono ports; a
  default track output; 24 px rows; messages wrap or get a tooltip; the panel
  scrolls inside its frame.

### 12. Bounce Mix: no destination and a duplicated primary action (Bounce) - M
- Wrong: no folder or "Add to session" choice; `32-bit float` is greyed without a
  reason when FLAC is picked; the render choice and the button both say real
  time; the panel covers the timeline.
- Pro Tools: Source, Format, Bit depth, Sample rate, Offline, Import after
  bounce, location, name.
- Fix: destination row with folder and `Import into session`; tooltip on disabled
  depths; one `Bounce` button whose label follows Render; the title shows the range.

### 13. Insert states are hard to read (Mix, plug-in panel) - M
- Wrong: insert slots show a name plus `K` and a tint; bypass, inactive and
  refused look alike at slot size. In the panel `A/B`, `Make inactive`,
  `Remove`, `Editor` carry the same weight; three meters say `no data`.
- Pro Tools: bypass is dim, inactive is italic grey, one click toggles bypass.
- Fix: left dot (green active, amber bypass, grey inactive); dim name when
  bypassed; `Remove` in the danger token, away from `Editor`; fold the three
  `no data` rows into one line.

### 14. Preferences: audio device is hidden and scopes are mixed (Preferences) - M
- Wrong: playback engine, device, click, count-off, paths, display, editing and
  nudge in one column; `on`/`off` are lowercase pairs unlike the other buttons;
  "This engine cannot change its audio device from here" with greyed Refresh and
  Apply gives no next step. The audio device is the key choice for a UMC1820 user.
- Pro Tools: Playback Engine is its own dialog; Preferences use tabs.
- Fix: tabs Audio, Session, Display, Editing; device, buffer and rate first; the
  engine-owned case says what to do.

### 15. A permanent warning banner and key-hint strip on every screen (all) - S
- Wrong: yellow engine banner plus `Keys: Default space=toggle_record ...` take
  about 70 px at the bottom of Edit and Mix. Demo-only content today; check what
  the real UI reserves.
- Fix: one 22 px status line, warnings as a counted badge, key hints on demand.

### 16. Mix buses and auxes are off screen in the default view (Mix) - S
- Wrong: 96 px strips, 14 visible, a scrollbar under the names; the bus and aux
  strips (Drums, Verb, Delay) are not visible without scrolling.
- Fix: group them to the right with a divider and header band; add a 72 px narrow
  strip option.

## Smaller points
- Showing inserts A-J (`mix-views-expanded`) shrinks the fader; keep the fader
  height constant and scroll the slot list.
- Fader scale text (9 px, `text.dim`) is hard to read.
- The red pre-roll block at the start of every Edit track reads as an error;
  use a neutral token.
- Delete-tracks confirm is clear (count, clips, Undo note); keep it.
- All toolbar icons render in this build (the "invisible icons" complaint looks
  fixed), but without hover labels I could not check what each one does.

## Top 10 to fix next
1. In/Out labelled chips on the Edit header, shared with Mix (finding 1, M).
2. Main shows `Out 1-2` once (finding 2, S).
3. Output menu with our numbering, grouped and scrollable (finding 3, S).
4. Two-row Edit header, no truncated names (finding 4, M).
5. Mono/stereo and kind badges (finding 5, M).
6. Mix strip sections with headers and send level bars (finding 6, M).
7. Distinct Bus and Aux Input strips, chooser headings, popups kept on screen (finding 7, M).
8. Toolbar: text edit modes, fixed counter, no overlap (finding 8, M).
9. I/O Setup tabs Input, Output, Bus, Main (finding 11, L).
10. Bounce destination and one primary button (finding 12, M).

After these: Edit header views (9, L), insert states (13), Preferences tabs (14).
