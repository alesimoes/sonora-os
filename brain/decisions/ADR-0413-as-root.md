# ADR-0413: AS Root, a low boost that follows the note the guitar is playing

Status: Accepted (dsp-engineer, 2026-12-27). Written without a build: nothing
here is compiled or measured; section 8 lists what is open. The name is
provisional.

## Summary

- §1: The whole take is analysed offline, once, and gives a **note map**: a
  timeline of fundamentals the user sees and corrects.
- §2: The map reaches the plugin as the **automation lane** of its parameter
  `note` (Hz, 0 = no note). No file slot, no protocol or format change.
- §3: Detection is a tracker of its own in `common/pitch` (`root_line`), on the
  raw take of a track the user picks (the DI), read from disk: a muted DI works
  and no insert colours it.
- §4: `root` (AS Root) adds to the untouched input a band at the note, on each
  side's own signal (Boost), or a tone at it (Tone); an optional mono tail; the
  added signal is ducked by a key and held under a limit.
- §5: The defaults are the owner's choice in a blind listening round: Boost,
  +6 dB, Q 4, 25 ms gain, 12 ms pitch, no tail.
- §6: No live pitch following. §7: checks. §8: open.

## Context

The owner wants the fundamental of the note being played raised, moving to the
next fundamental when the note changes, to give a guitar body and ambience in
the low end. A fixed low shelf raises whatever is there; AS Sub follows a
single line live and adds the octave below. A distorted chord hides its own
fundamental, and a live tracker decides after the note has started.

What existed: `common/pitch` (YIN, pYIN, note segmentation; one voice), AS
Sub's zero-crossing tracker and AS Tuner's detector (one voice, live), and the
detector of AS Guitar Layer (ADR-0381), which reads chords. The last was the
first choice and does not fit: it is built for a distorted guitar in standard
tuning, so a winner under 77 Hz is read as half the root of a power chord and
doubled, and its document stops at C2. The owner's guitars are played down
there. A prototype with a one-voice tracker had a note in about half the frames.

## 1. The map

`ui/root_notes`: notes `[start, end)` in session frames with a pitch in Hz, a
confidence and a muted flag. The detector joins repeats of one root less than 250 ms apart into one
note, so a run of palm mutes is one stretch and not a boost that opens and
closes with every stroke; a shorter hole between two notes goes to the first.
The user can move a note by semitones or octaves, drag its ends, mute, delete
and add.

## 2. How the map reaches the plugin

A plugin in our hosts is not told where the song is. `native::Transport` has a
tempo and an offline flag; the VST3 host counts samples since activation, and
the LV2 host sends no time position. A map in a **file slot** would therefore
need the song position added to the engine's clock region, both hosts, the
bundle glue and the SDK: a contract change on the real-time path. That is
the very protocol change a file slot was meant to avoid.

A lane on `note` needs none of it. The engine already plays plugin lanes on
the frame the chain's input carries (ADR-0027 §5), so the note and the audio
it belongs to stay together through play, locate, loop, latency compensation
and bounce. The lane is in the session file, is replaced by one
`EditAutomation` (one undo step) and is visible as automation. It is also
ADR-0011 §4.1's rule: analysis gives settings for an ordinary processor.

Each note is written as a step, two points at one frame, so nothing is
interpolated; a gap is 0. A lane holds 65536 points, about 16000 notes. The
lane is the only copy of the map: opening the window reads it back. Muted
notes are not in it, so they do not come back.

The plug-in's own panel carries a row over its controls, for this plug-in only:
"Note Map..." and whether there is a map. Without one nothing is raised, so that
is the first thing the window says.

Limits, said in the window: buses and the Master carry no plugin lane, so the
insert must be on a track; the LV2 bundle only (a VST3 value is normalised and
its key is a number); the track's automation must not be Off or Write.

## 3. The source and the detector

The user picks any audio track; one whose name has the word "DI" is offered
first, else the insert's own. The interface reads the playing playlist's
regions from the session's files on a thread of its own and sums the channels to
mono from session frame 0. Not a bounce: the engine refuses to bounce a muted
track, which a DI usually is, and a bounce passes the inserts. Region gain
and fades are not applied: they do not move a pitch. A warped region needs
nothing special, Warp prints a file.

`pitch::find_root_line` separates two questions a pitch tracker mixes:

- **Is something sounding?** The take's own level answers, against its loud
  parts. A chord, a palm mute or a noisy pick is not periodic enough for a
  tracker to call it voiced, but it is sounding, so it gets a note. This is
  what the coverage rests on.
- **Which root?** Per 10 ms, the partials of a 140 ms window score every root
  from 36 to 400 Hz on a 25-cent grid: a harmonic sum, scaled by how much of
  what sounds the root and its fifth explain, and by how much of the root itself (or of its 5th and 7th partials) is there. A power chord has
  the whole series of the note an octave under its root except those, so it is
  read as its root; a thin note with a weak fundamental has them and keeps it.
  A Viterbi path over the sounding stretch then pays for every change of root,
  so one odd window does not move the note.

A note starts where the level rises, if it does near the change of path.

## 4. The processor

`out = in + g * added`, with one `g` for both channels.

- **Boost** (`enhance`): `added = (10^(boost/20) - 1) * BP(in)` on each channel
  by itself, BP the trapezoidal SVF band-pass with 0 dB at the note. Input plus
  this is exactly a bell of `boost` dB. One instance on a stereo track or one on
  each of two mono tracks do the same thing. Prewarped bilinear is enough: the
  note is at most 500 Hz.
- **Tone** (`generate`): a mono sine at the note, at `level` dB under the
  input's own level. When the input has that fundamental the sine is pulled into
  phase with it (a quadrature detector and a first-order loop, 50 ms, at most
  3 % of the frequency), or the two would beat; when not, it runs free.
- **Tail** (`tail_mode`, off): mono resonators at the note, fed with the added
  signal, T60 = `tail`, at `tail_amount` under it (-14 dB; in the prototype a
  tail as loud as the boost was too much). It takes the place of that share of
  the direct part while the note holds, so a held note does not get louder. A new note takes another resonator: the old one rings at its pitch.
- **Duck**: the key (the bass, through a bus), low-passed at 200 Hz, lowers the
  added signal by what it exceeds `duck_threshold`, at most `duck` dB.
- **Limit**: the added signal never exceeds `limit` dBFS. No look-ahead, so the
  first crest of a loud note is held by the gain itself.

Latency 0 in every setting. Listen plays the added signal alone and never in a
bounce (ADR-0389 section 6).

The insert goes after any high-pass: before it, the cut takes the boost away.
Where the cut is above the note (the owner's riff tracks: 36 dB an octave and
more at 88 Hz, on a C2 of 65 Hz) little of the fundamental is left to raise, and
Tone is the source to use. The help says both.

## 5. Note changes, and the defaults

There is one band. Its pitch glides to the next note (one pole, 12/25 of
`glide`) and its gain opens and closes with the notes (two equal poles that
together take about `glide`, so there is no corner). Out of silence the pitch starts at the note.

On 2026-12-27 the owner compared blind, on headphones, his rhythm guitars with
no boost, with the following boost, and with the boost and a short tail. The
prototype was a bell at the fundamental from the clean DI, +6 dB, Q 4, 25 ms of
gain and 12 ms of frequency smoothing, left and right each from its own DI. The
boost alone was preferred and also had the most low-end ambience. So those are
the defaults and the tail is off. One round, one song. The prototype's filters
were taken as one-pole time constants; that is an assumption, and this code has
not been compared with the prototype.

## 6. Not done: live following

A live detector good on distorted chords needs a long window: at 82 Hz, tens
of milliseconds after the pick, and it would guess where the map knows. Without
a map, `note` set by hand is a fixed bell.

## 7. Checks

`dsp_root`, `native_root`: boost at the note and not at others, the note
change's residue, each side by itself, the mono sum, level of the tone, limit,
duck, tail, no heap call. `pitch_root_line`: roots and coverage on plucked
lines, power chords, palm mutes and drop tunings. `ui_root_notes_map`, `_lane`,
`_take`: the map, the lane and back, the take and its thread. `ui_root_window`: the window, and that no two texts overlap.

## 8. Open

Nothing is compiled or run. The bars are estimates, golden files are not
generated, CPU is not measured (`EXPERIMENTAL`: built, and installed only by a
build with `SONORA_INSTALL_EXPERIMENTAL=ON`).

The detector's algorithm was tried as a numpy model, not as this code. On
synthetic plucks (three tunings, single notes and power chords, 4 to 11 notes a
second) 89 % of the note time had the right root, 64 % before the "explains" factor
was added; fast palm-muted chords are the weak case, 82 to 84 %. On 8 s pieces of
the owner's left and right rhythm takes every sounding frame had a note, and
the two performances, analysed apart, agreed on 88 % (a held riff), 67 % and 59 %
(busy parts), 4 to 11 % an octave apart. Agreement is not truth: a mistake both
make counts as right. A dyad with the fifth in
the bass is read as its lowest note. The first 50 ms of a generated tone may be
partly out of phase.
