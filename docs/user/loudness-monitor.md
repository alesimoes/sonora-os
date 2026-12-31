# AS Loudness: the loudness and stereo monitor

Status: written, not built or run. This page describes what the window is
meant to do; check it against the build.

AS Loudness is a window that watches one strip at a time (the master, a bus
or a track) and shows how loud it is and how its stereo image behaves. It
only looks: it changes nothing in the mix or in the recording.

## Opening it

- Setup > AS Loudness... (opens on the master).
- Track menu > Monitor loudness (opens on the selected track).
- The loudness screen over the Mix window has an AS Loudness... button.

The window can be moved by its title bar and resized by the corner at the
bottom right. Closing it (the cross) stops the monitoring. While the program
runs it comes back where you left it.

## Choosing what to watch

The Source field at the top lists Off, Master, the buses and the tracks. One
source at a time. Choosing another restarts the integrated figure and the
range, because they would otherwise mix two strips. Alt-click on the field
picks the Master.

## Reading it

Left: the goniometer shows the stereo image as dots. A vertical line is mono;
a diagonal is one channel alone (L or R); a horizontal line is out of phase,
which will cancel on a mono speaker. Under it, the balances (left-right and
mid-side, in dB) and the correlation needle from -1 (out of phase) to +1
(mono); the trace beside it is the last 60 seconds.

Right: Integrated loudness (LUFS), loudness range (LU) and true peak (dBTP);
momentary and short-term bars against the target (the white tick); the
histogram of how long the programme sat at each loudness; and the dynamics
graph of short-term loudness and range over time.

## The lamps

- Over target: the integrated loudness is above the target plus its tolerance.
- True peak: a peak went over the ceiling. It stays lit until you press RESET.
- Phase: the correlation stayed under its threshold (0) for the hold time
  (3 s).

The lamps are visual; there are no sounds. If the engine is not answering,
every figure shows `--`, the scope is empty and the lamps are dark with
"no reading": a dark lamp then does not mean "all is well".

## RESET

Restarts the integrated figure, the range, the histogram, the history and the
held true-peak lamp.

## Comparing with reference songs

The Reference button at the top turns the window into a comparison with
finished records. Add up to 8 of them (WAV, BWF or MP3): drop the files on
the window, use Add reference, or type a path and press Enter. Each is
measured once; the curve is kept with the session, so it still works if the
file or its drive is gone (the row then says so). The audio is not copied.

Press play. The top plot shows the average of the references that are on and
the average of your mix after the master, at the same level. The lower plot
is the difference: red where the mix has too much, blue where it has too
little, labelled with the frequency and the decibels. Under each red or blue
region is the bus or track that occupies most of that band before the master,
and the plot below shows each one's part of every frequency. A label says who
is there, not who is to blame: check by ear.

The average runs since Reset; Last 10 s shows only what was just played, to
try a change. Nothing is measured while recording, while anything is soloed
or while stopped. The references are measured with a window of about a third
of a second, so very short songs or silence are refused.

## What is not there yet

Changing the lamps' thresholds from the window, remembering the window's
place after the program is closed, and opening the monitor from a Mix strip's
own menu. The refusal texts (for an engine without the monitor) stay on the
window until cleared; they are not a passing message.
