# Sync Tracks

## What it is

Sync Tracks lines up the notes of your tracks with the beat heads of the
drums. The reference is the kick and snare. The analysis finds where the head
of the tempo is (each reference beat head), looks only at +-50 ms around each
head in the other tracks, and moves the notes it finds there that are off by
more than the tolerance. It does this offline, for the whole session, as one
undo step, "Sync Tracks" (ADR-0353).

## What it helps with

Aligning bass and guitars against the drums by hand: finding each note,
cutting before its attack, sliding it, adding a crossfade. On a full song
that is hours of work. Sync Tracks does the same cuts, slides and crossfades
in one pass, and shows a preview before anything changes.

## What it does not do

- No pitch change and no time-stretching. Pieces are cut and slid, never
  stretched.
- Nothing outside the window: a note farther than 50 ms from every
  reference head is not scanned and not moved.
- It does not fix a performance beyond that window (a note 80 ms from the
  head is not pulled onto it).
- It does not move MIDI tracks, and it does not change tempo maps.

## Status (read this first)

- Validated on synthetic audio only: clicks, drum-like bursts, bass and
  guitar-like tones with known offsets. Nothing has been checked by ear on
  real multitrack recordings yet.
- Guitars and bass follow the same head-window rule as the other tracks.
- The special guitar rules (beating zones, phase consensus offset,
  same-source linking) are in the code but belong to v1.1. They are only
  switched on if they prove themselves on real recordings.
- Next step: validation on the owner's own session.

## How to use it

1. Save the session. The analysis reads the saved file, so unsaved edits
   are not seen. Then open Edit > Sync Tracks... (Ctrl+Alt+Shift+Y in
   every key map).
2. Choose the reference (the **Follow** choice). **Auto** takes the drums,
   kick and snare. You can also name a track.
3. Choose a **Preset** (see the table below). The default is Natural.
4. Press **Analyse**. It runs outside the audio engine with progress;
   Cancel stops it and changes nothing.
5. Read the preview (below).
6. Press **Apply**, or Cancel. One Undo puts every region back.

## The rule, step by step

1. Whole-track constant lag (recording latency) is corrected first, up to
   Max offset (120 ms by default).
2. For each reference head, the analysis scans +-50 ms (forward and back)
   in each other track and finds the note there.
3. If the note's offset from the head is more than the **tolerance**, the
   note is aligned to the head: the audio is cut just before the attack, the
   piece is shifted, and the join gets an equal-gain S-curve crossfade.
4. If the offset is within the tolerance, the note is left exactly as played.
5. Notes farther than the scan window from every head are not scanned and
   not moved. They keep the shift of the piece they lie in.

## Settings

| Preset | Tolerance | Strength | Use it for |
|---|---|---|---|
| Tight | 1.5 ms | 100 % | a programmed, machine-tight feel |
| Natural (default) | 5 ms | 100 % | tighter, but still a band playing |
| Loose | 10 ms | 50 % | fixing only the obvious flams |

In v1 Natural has strength 100 %: a note 40 ms out ends on the head.

**Advanced** shows the numbers. Changing one shows the preset as Custom.

| Setting | Range | Default | Meaning |
|---|---|---|---|
| Tolerance (ms) | | 5 | the ceiling of acceptable error: a note off by more than this is aligned, a note within it is left alone |
| Strength (%) | 0-100 | 100 | how much of the error is removed (50 % moves it half-way) |
| Scan (ms) | 10-60 | 50 | half-width of the window around each head |
| Max offset (ms) | 20-120 | 120 | largest whole-track constant lag that is corrected first |

## The preview

Summary:

- measured BPM next to the session's BPM;
- the key, found from the pitched tracks;
- how many tracks will move and how many are left alone.

**Set session tempo** writes the measured BPM into the session. It is a
separate button and a separate undo step from Apply.

One row per track:

- status (Moves, Reference, or Left alone) and the reason;
- confidence;
- number of cuts;
- median and largest offset in ms;
- the worst join;
- the offset of each piece in ms.

## What it does to your regions

- A piece starts just before a note's attack, so the attack hides the join.
- Every join is an equal-gain S-curve crossfade. Each join is measured
  before it is made; a join that would dip, step or kink is not made.
- A track with only a constant lag is shifted whole, not cut.
- The tracks of a group with the Edit attribute, and the two sides of a
  stereo pair, get identical cuts and shifts, so drum mics keep their phase.
- Pieces are named after their region: "Bass 03", "Bass 03.2", and so on.
  Fades, clip gain and the gain line stay as they were.

## When a track is left alone

The preview lists the reason. Typical ones: too few clear notes; already in
time; it is more than Max offset off as a whole (move it by hand, then run
again); its tempo disagrees with the reference (for example a wrong guide
track), so it is left alone rather than forced. A track is never moved on a
guess (confidence under 0.5). MIDI tracks are not analysed.

## Troubleshooting

- **Nothing moves.** Check the reference: is Follow on the drums, or on a
  track that has clear attacks? Check the track is not already in time (all
  notes within the tolerance; try Tight). Check there are enough clear
  attacks: a pad or a very quiet track gives too few. Read the reason in
  its row.
- **The window shows old results or no notes.** Save the session first and
  run Analyse again. The analysis reads the saved file.
- **A track says its tempo disagrees.** It is probably a guide track or a
  loop at another tempo. It is left alone on purpose.
- **A track is off by more than 120 ms.** Move it by hand close to the
  drums, then run again.

## Limits

- One undo step holds at most 256 tracks, and one track at most 65,536
  regions. Over either limit Apply is refused with the numbers.
- Only the active playlist of each track is synced.
- If you edit the tracks after the analysis, Apply asks you to analyse
  again.
- Automation stays where it is on the timeline.
- Bleed moves with the track it was recorded on.

## Ideas parked (not in v1)

Tick-grid mode, operator BPM / tap / count, BPM rounding, a first-entry
stage, a guide toggle, a tempo map, stretching.

**Next goal (owner, 2026-12-01): align the drums themselves.** Measure the
tempo of the whole drum set and bring the whole kit (kick, snare, hats, toms,
overheads, moving together as a group) onto the measured BPM, so the drums sit
on the grid too. In v1 the kick and snare are the reference and are not moved.
This comes after the first test of v1 on the owner's real session.

## Command line

    sonora-analyze sync-tracks --session S [--reference auto|TRACK]
                   [--tracks ID,...] [--tolerance MS] [--strength 0..1]
                   [--out report.json]

It writes the report the window reads; it never changes the session.
Flags follow the code of the branch; check `--help` for the current list.
