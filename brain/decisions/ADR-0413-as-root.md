# ADR-0413: AS Root, a low boost that follows the note the guitar is playing

Status: Accepted (dsp-engineer, 2026-12-27). Written without a build: nothing
here is compiled or measured; section 8 lists what is open. The name is
provisional.

## Summary

- §1: The whole take is analysed offline, once, and gives a **note map**: a
  timeline of fundamentals the user sees and corrects.
- §2: The map reaches the plugin as the **automation lane** of its parameter
  `note` (Hz, 0 = no note). No file slot, no protocol or format change.
- §3: Detection is AS Guitar Layer's, on the raw take of a track the user
  picks (the DI), read from disk: a muted DI works and no insert colours it.
- §4: `root` (AS Root) adds one mono signal to the untouched input: a band at
  the note (Enhance) or a tone at it (Generate), with an optional tail, ducked
  by a key and held under a limit.
- §5: Two voices cross over on a note change; nothing steps.
- §6: No live pitch following. §7: checks. §8: open.

## Context

The owner wants the fundamental of the note being played raised, moving to the
next fundamental when the note changes, to give a guitar body and ambience in
the low end. A fixed low shelf raises whatever is there; AS Sub follows a
single line live and adds the octave below. A distorted chord hides its own
fundamental, and a live tracker decides after the note has started.

What existed: `common/pitch` (YIN, pYIN, note segmentation; one voice), AS
Sub's zero-crossing tracker (one voice, live), AS Tuner's detector (voice,
live), and the detector of AS Guitar Layer (ADR-0381): onsets, harmonic
contrast, power chords read as root + fifth + octave, pYIN to refine. The last
one is the only one that reads chords, and it returns the root first.

## 1. The map

`ui/root_notes`: notes `[start, end)` in session frames with a pitch in Hz, a
confidence and a muted flag. From the detector's document it keeps each note's
root, leaves out roots above 400 Hz (no low end to raise) and joins repeats of
one root less than 250 ms apart, so a run of palm mutes is one stretch and not
a boost that opens and closes with every stroke. The user can move a note by
semitones or octaves, drag its ends, mute, delete and add.

## 2. How the map reaches the plugin

A plugin in our hosts is not told where the song is. `native::Transport` has a
tempo and an offline flag; the VST3 host counts samples since activation, and
the LV2 host sends no time position. A map in a **file slot** would therefore
need the song position added to the engine's clock region, both hosts, the
bundle glue and the SDK: a contract change on the real-time path. That is the
option the task preferred if a protocol change was the only other one; it is not.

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

Limits, said in the window: buses and the Master carry no plugin lane, so the
insert must be on a track; the LV2 bundle only (a VST3 value is normalised and
its key is a number); the track's automation must not be Off or Write.

## 3. The source

The user picks any audio track; one whose name has the word "DI" is offered
first, else the insert's own. The interface reads the playing playlist's
regions from the session's files on a thread of its own, sums the channels to
mono, and writes a scratch WAV from session frame 0 for `sonora-analyze
guitar-layer analyze`. Not a bounce: the engine refuses to bounce a muted
track, which a DI usually is, and a bounce passes the inserts. Region gain,
fades and Warp are not applied; the first two do not move a pitch, and a
warped region is refused with its name, because its notes are elsewhere.

## 4. The processor

`out = in + g * mono(added)`; the same `added` goes to both sides, so the
sides of the input are untouched and the mono sum gains the whole of it.

- **Enhance**: `added = (10^(boost/20) - 1) * BP(mid)`, BP the trapezoidal SVF
  band-pass with 0 dB at the note. Input plus this is exactly a bell of `boost`
  dB. Prewarped bilinear is enough: the note is at most 500 Hz.
- **Generate**: a sine at the note, at `level` dB under the input's own level.
  When the input has that fundamental the sine is pulled into phase with it (a
  quadrature detector and a first-order loop, 50 ms, at most 3 % of the
  frequency), or the two would beat; when it has not, the sine runs free.
- **Tail**: a resonator at the note, fed with the added signal, T60 = `tail`.
  Half and half with the direct part, so a held note does not get louder.
- **Duck**: the key (the bass, through a bus), low-passed at 200 Hz, lowers the
  added signal by what it exceeds `duck_threshold`, at most `duck` dB.
- **Limit**: the added signal never exceeds `limit` dBFS. No look-ahead, so the
  first crest of a loud note is held by the gain itself.

Latency 0 in every setting. Listen plays the added signal alone and never in a
bounce (ADR-0389 section 6).

## 5. Note changes

A voice is one note: its filter, its sine, its gate. A new note takes a free
voice, whose gate opens while the old one closes over `glide` ms on a
smoothstep. The gate is before the filter, so the filter rings out instead of
being cut. A move under 35 cents retunes the voice in place. Eight voices
cover the tails of eight notes; taking one that still rings leaves its last
value decaying over 2 ms.

## 6. Not done: live following

A live detector good on distorted chords needs a long window: at 82 Hz, tens
of milliseconds after the pick, and it would guess where the map knows. Without
a map, `note` set by hand is a fixed bell.

## 7. Checks

`dsp_root`, `native_root`: boost at the note and not at others, the note
change's residue, mono, level of the tone, limit, duck, tail, no heap call.
`dsp_guitar_layer_roots`: roots of clean DI-like and power-chord lines.
`ui_root_notes`: the map, the lane and back. `ui_root_window`: the window, and
that no two of its texts overlap.

## 8. Open

Nothing is compiled or run. The bars are estimates, golden files are not
generated, CPU is not measured (`EXPERIMENTAL`: built, not installed). The
detector ignores roots under 65.4 Hz (C2) and may read a single note under
77 Hz an octave high: the octave buttons correct it. Never tried on a real DI.
The first 50 ms of a generated note may be partly out of phase.
