# Sync Tracks

## What it is

Sync Tracks puts the note heads of every track back in time with a
reference. It cuts regions where the timing changes, slides each piece, and
joins the pieces with crossfades, all offline. It is the work of lining up
drums, bass and guitars by hand, done for the whole session in one go. It
also measures the song's tempo and key. Apply is one undo step, "Sync
Tracks", and one Undo puts every region back where it was (ADR-0353).

## How to use it

1. Save the session (the analysis reads the saved session from disk), then
   open Edit > Sync Tracks... (key: Ctrl+Alt+Shift+Y in every key map).
2. Choose the reference. **Auto** takes the tightest rhythmic part, which is
   the drums when there are drums. **Grid** follows the detected beat and
   is offered only when the song was recorded to a click. You can also name
   a track.
3. Choose how hard it corrects (**Preset**, next to Follow). Two numbers
   are behind each preset:
   - **tolerance**: only notes off by more than this are corrected; notes
     closer than that are left exactly as played;
   - **strength**: how much of the error is removed (100 % puts the note
     on the reference, 50 % moves it half-way).

   | Preset | Tolerance | Strength | Use it for |
   |---|---|---|---|
   | Tight | 1.5 ms | 100 % | a programmed, machine-tight feel |
   | Natural (default) | 5 ms | 80 % | tighter, but still a band playing |
   | Loose | 10 ms | 50 % | fixing only the obvious flams |

   The line under the choice says what the current one does in words.
   **Advanced** shows the two numbers; changing either one shows the
   preset as **Custom**. The window remembers your last choice.

   | Advanced | Default | Range | What it does |
   |---|---|---|---|
   | Scan | 80 ms | 20..150 ms | a note within this of a beat head is that beat's and is aligned to it; a note in the outer 10 % of the window is left where its piece puts it |
   | Max lag | 120 ms | 20..120 ms | the largest constant offset of a whole track found before the per-beat alignment |

   On a band played without a click, each track first takes one constant
   lag, then every beat it plays on is aligned within the scan. A track
   with notes near under 30 % of the beats it plays on is left alone. The
   reason line says how many beats had their nearest note beyond the scan.
4. Press **Analyse** (save the session first: unsaved edits are not seen). The analysis runs outside the audio engine and shows
   its progress (a large session can take up to 3 minutes). Cancel stops
   it cleanly and changes nothing.
5. Read the preview:
   - the measured tempo next to the session's, its class (to a click,
     live, or varying) and the key, found from the pitched tracks;
   - one row per track: what will happen ("Moves", "Reference", or "Left
     alone" with the reason), the confidence, the number of cuts, the median
     and largest shift in ms, the worst join, and each piece's shift in ms.
6. Press **Apply**, or Cancel. **Set session tempo** is a separate button
   and a separate undo step.

## What it does to your regions

- A piece starts just before a note's attack, so the attack hides the
  join. Guitars and bass have no silences, so the cut points come from the
  notes, never from quiet stretches.
- Each join is chosen where the outgoing and incoming audio match in phase,
  and its crossfade length suits the material. Before a drum hit it is 3 to
  10 ms. On sustained notes that are in phase it is 20 to 80 ms. Where a
  held note's two copies are out of phase it is a short splice where the
  two waveforms agree. Every join is measured before it is made: a join
  that would dip, step or kink is not made, and the two pieces stay as one.
- A track whose timing does not change is shifted whole, not cut. A take
  that wanders gets as many cuts as it needs, hundreds if need be. No piece
  is shorter than about three quarters of a beat.
- The tracks of a group with the Edit attribute, and the two sides of a
  stereo pair, get identical cuts and shifts, so drum mics keep their
  phase.
- Pieces are named after their region: "Bass 03", "Bass 03.2", "Bass
  03.3", and so on. Fades, clip gain and the gain line stay as they were.
  Nothing is heard from outside a region's own trimmed span.
- Where two moved regions would overlap, the earlier one is trimmed to the
  later one's start and ends in a fade-out of at least 5 ms.

## When a track is left alone

The preview lists every track it will not move and says why. The reasons
are: too few clear notes; it does not follow the reference's rhythm; it is
about N ms off as a whole (move it by hand, then run again); already in
time; or no clean place to cut. A track is never moved on a guess (a
confidence under 0.5). MIDI tracks are not analysed.

## Limits

- One undo step holds at most 256 tracks, and one track at most 65,536
  regions. Over either limit, Apply is refused with the numbers, and
  nothing is applied.
- Only the active playlist of each track is synced. The preview says when a
  track has other playlists.
- If you edit the tracks after the analysis, Apply asks you to analyse
  again. Edits you have not saved before Analyse are not seen by the
  analysis, so save first.
- Shifts are at most 60 ms by default. Automation stays where it is on the
  timeline.
- Bleed moves with the track it was recorded on. Ungrouped tracks that are
  really the same source (a DI and its amp) are flagged: group them before
  applying.
- Time-stretching inside a note and tempo maps that change within the song
  are not done; the slides are cut and slide only.

## Align drums (Phase 2)

In the first stage the drums are the reference and are never moved. Align
drums, off by default, also lines the kit up with its own measured tempo,
so that no kick lands on the one before it (a run-over).

1. Switch **Align drums** on and pick a kit preset:
   - **Minimal** (the default) moves only the hits that sit outside the
     tolerance and the run-over kicks, and only to the edge of the
     tolerance, not onto the grid. Most hits are not touched at all.
   - **Natural** brings every hit beyond 5 ms to 20 % of its deviation.
   - **Tight** puts every hit beyond 5 ms on the grid.
2. Press **Analyse**. The window lists the tracks it thinks are the kit,
   with their roles (kick, snare, overhead...), and every other audio track
   unticked. Tick what belongs with the kit (a reverb return fed only by
   the drums, for example), untick what does not, and press **Confirm kit**.
   Nothing is applied to the drums until the list is confirmed and the
   analysis ran on exactly that list: if you changed it, analyse again.
3. Read the tempo windows: "bars 1-24: 109.8 bpm, bars 25-40: 111.6 bpm",
   each with its confidence and hit count, or "one tempo fits: 110.2 bpm".
   A window under 0.5 (a break, a solo out of time) is listed and not used:
   no hit in it moves.
4. Read the run-overs: bar, beat, what happened and "fixed" or "too close
   to separate". Click one to go there.
5. Press **Apply**: the kit and every other track move as one undo step.

**Write the tempo map (N windows)**, off by default, writes one tempo entry
per window, so that the click and the ruler follow the performance. Turn it
on before you analyse: the alignment then targets the beats of that exact
map, so the ruler and the audio agree to the frame (the window refuses a
map the analysis did not target). The map is written as its own step,
before the audio, on the Undo Tempo stack: undoing Sync Tracks leaves the
map. **Restore the previous tempo** puts back the map it replaced, exactly;
after any other tempo edit it refuses and Undo Tempo is the way back. MIDI
and instrument tracks follow the new map, so their notes may move against
the audio; the window warns when the session has any.

Status: Align drums is checked only on synthetic drum kits (steady, speeding
up, slowing, an abrupt change, fills, a break, run-overs). It has not yet
been checked on a real recorded kit.

## Command line

    sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK]
                   [--tracks ID,...] [--tolerance MS] [--strength 0..1]
                   [--keep-feel all|ID,...] [--out report.json]
                   [--align-drums [--kit-preset minimal|natural|tight]
                    [--kit ID,...] [--write-tempo-map]]

Without `--tolerance` / `--strength` it uses Natural (5 ms, 0.8).

It writes the report the window reads; it never changes the session.

## Not verified yet

The figures above come from synthetic tests: clicks, drum-like bursts, and
sustained bass and guitar-like tones with known offsets. The thresholds
have not yet been checked by ear on real multitrack recordings.
