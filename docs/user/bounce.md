# Bounce Mix

## What it is

File > Bounce Mix writes the mix to a file in the session's `Bounced Files`
folder. It is not added to the tracks. Two things changed (ADR-0302).

## How to use it

1. Open Bounce Mix. **Normalise** is on at **-9 LUFS**. Change the target
   with the - and + buttons (-30 to -6), or switch Normalise off.
2. In **RANGE** choose:
   - **Whole session**: from the start to the end of the last region.
   - **Selection**: the Edit selection (greyed "No selection" without one).
   - **Loop range**: the loop (greyed "No loop range" without one).
   - **Custom**: type START and END as the main counter reads.
   - **Marker**: pick a marker from the list under the choices. A marker with
     a range (a selection memory location) bounces that range; a plain marker
     bounces from it to the next marker, or to the end of the session for the
     last one. Greyed "No markers" when the session has none.
   The window opens on Marker when a marker with a range is named `bounce`
   (any case), else on Selection when the Edit selection is a range, else on
   Whole session.
3. **Let effect tails ring out** extends the end by the length field (3 s).
   It is off for the whole session and on for a part of it.
4. **WARM-UP** (2 s) is played first and thrown away, so plug-ins settle
   before the start. The row shows only if the engine offers it.
5. The window shows the file length. With the name field empty, a range file
   is named `<session> Bounce 00m12s300-00m45s000` (start-end, no colons). The
   whole session keeps the plain name.

## Limits

- When a bounce ends the window shows the file's integrated loudness, its true
  peak and the gain Normalise applied.
- Normalise applies one gain and never raises the true peak past -1 dBTP. A mix
  without a limiter can end quieter than the target: the window then says
  "Target not reached" and by how many dB.
- The figures are of the mix as rendered. An MP3 encoder or a sample-rate
  change can move the true peak by a few tenths of a dB.
- Normalise does not apply to one file per track or bus (stems).
- Offline is faster but runs no plug-in inserts. Real time plays the session
  and records the master, inserts included, and only for the main mix.
- In real time, a plug-in that answers too late leaves a gap in the file. Each
  such block counts as a dropout, in the report and for stopping on one.
- A range file matches the same range cut from the whole bounce exactly when
  rendered offline. In real time it matches within the warm-up: a reverb that
  had rung longer than the warm-up differs.
- An empty or invalid range keeps OK off and the window says why. A marker
  that starts at or past the end of the session is refused the same way.

## What it does not do

- -9 LUFS is only the window's default. It is not forced on any file.
- The warm-up is never written to the file.
