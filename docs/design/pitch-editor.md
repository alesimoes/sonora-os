# Pitch editor (ADR-0360, ADR-0398)

The note editor for one recorded vocal. It extends the Note Pitch panel
(`ui/pitch/qt`); the look is ours, drawn with the shared Theme tokens.

## Opening it

Select a region, then any of:

- **Right-click the region** in the Edit window > **Edit pitch…**.
- **The track's insert menu** > **Pitch Editor…**: right-click an insert slot
  in the Mix window (empty slots included), or an insert cell of the track
  header in the Edit window (header Inserts view). It acts on the selected
  region of that track, is not a plug-in and takes no slot.
- **Edit menu > Clip > Edit Vocal Pitch…**, or the track's playlist menu (the
  small arrow in the track header) > **Edit pitch…**.

A key profile may bind `pitch.edit`. A greyed entry says why.

A track with pitch edits shows a **Pitch** marker beside its inserts (Mix
strip, and the Edit header's Inserts row); a click reopens the editor on the
edited region.

## Layout, top to bottom

| Part | Content |
|---|---|
| Title strip | "Note Pitch", region name, the badge **Edited from the original take** when the region plays a tuned copy, status at the right |
| Hint | one sentence on what to do |
| Notice band | held refusals; Dismiss |
| Roll | piano ruler; the session's beats; one bar per note at the pitch and time it will sound; a hollow bar where a moved note was sung; proposed places as outlines with a tag; the sung curve in grey; the result curve (from `target_contour()`) in white |
| Inspector | the selected notes, or every note when none is selected ("All notes") |
| Key bar | key, scale, **Found key** (back to the session's or the heard one), where the key came from, amount, **Correct to key**, drag snap |
| Timing row | what to align to, **Align**, amount, **Move N notes**, Cancel; absent when the engine cannot move notes |
| Bottom | zoom (-, +, Fit; the wheel scrolls), Listen, As sung, Play, Stop, Undo edit, Redo edit, the session's Undo; Reset, Close, Apply |

## Inspector

| Control | Range | Default | Meaning |
|---|---|---|---|
| Pitch (drag the bar, or -1 / +1) | within 700 cents of the sung pitch | as sung | the note it is tuned to |
| Centre | 0..100 % | 0 (100 after Correct or a drag) | how far from the sung pitch to the target |
| Drift | 0..100 % | 100 (50 after Correct) | how much of the slow wandering is kept |
| Vibrato | 0..200 % | 100 | the singer's own vibrato |
| Timing | 0..100 % | 100 once moved | how much of the note's move in time is kept; 0 is as sung |
| Glide | 0..1000 ms | 0 | 0 keeps the singer's timing |
| Formant | -700..700 cents | 0 | voice colour |
| Gain | -48..12 dB | 0 | level of the note |
| New vibrato | off / on | off | starts from the sung vibrato and replaces it; where none was sung, 5.5 Hz, 30 cents, 250 ms delay, 300 ms attack |
| Rate / Depth / Delay / Attack | 0.5..12 Hz, 0..200 cents, 0..5000 ms | see above | the first turn switches New vibrato on |
| Split / Join | | | Split cuts the note where it was last clicked; Join merges the selected notes, or one with the next |

Double-click, Alt-click or Home on a dial returns it to its default.

## Key bar

The session key when it has one. Otherwise the estimate with its confidence.
Below 50 % the scale is Chromatic and the bar says so. Choosing a key or scale
by hand replaces the text with "chosen by you".

## Notes in time

Drag a note sideways to move it, by an edge to change its length. A note that
touches it gives way; a drag stops where the neighbours leave no room.

**Align** looks for the nearest grid line, or the nearest onset of the chosen
track, within 150 ms of each note, and only shows it: an outline and a tag with
the distance. Click a tag to refuse that note. **Move** does the rest, by the
amount, as one undo step.

## Hearing it

**Listen** plays the selected notes (or what is shown, 30 s at most) as edited,
**As sung** plays the same from the take. Neither changes the session. Apply
renders a tuned copy from the original take and puts it on the region; Play
starts the transport at the selected note. The editor stays open with the same
notes, and a new Apply renders from the original again. Reset and then Apply
gives a tuned region its take back.

## Refusals (held in the notice band, or in place of the editor)

- The engine has no `pitch.tune`: the editor is replaced by the reason.
- The take is not one voice, or nothing is voiced: the analysis' reason.
- A tuned region whose edit list or original is unreadable: named, nothing is
  analysed (tuning the tuned copy would stack artefacts).
- Nothing changed; more than 1500 notes; a shift past 700 cents.
- The engine stopped answering during a render: said, and the edits stay.
- Shifts past 500 cents warn that they can sound unnatural; so does a note
  stretched past 1.5 times or squeezed below two thirds.
