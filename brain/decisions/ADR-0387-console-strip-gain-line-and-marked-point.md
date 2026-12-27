# ADR-0387: Console strip top, clip gain line and the marked point

Status: Accepted (ui-engineer, owner's request of 2026-12-27).

## Summary

Every audio track works as a channel of a console: input trim, phase (ø),
high-pass, low-pass, then the inserts, with the same controls in the same
order on the Mix strip and the Edit header. Trim and phase are new,
`TrackMix::input_stage`; the filters are ADR-0371's, now with commands that
type a frequency. The clip gain line shows on every clip with its value and
is dragged up and down. The last click in time stays marked across the
rulers and the tracks, and a clip being moved is caught by it. Protocol 132,
session format 39, undo window format 31.

## Context

The owner asked for a line left where the timeline is clicked and one at a
clip being moved, so it lands exactly; for HP, LP and phase on every track;
for each track to work like a console channel, with the gain of a weak
channel adjustable; and for a gain line on the selected part of a clip.

## Decision

1. **Values.** `model::InputStage {trim_db, invert}` in `TrackMix`: trim -24
   to +24 dB in steps of 0.05 dB, 0 dB and normal phase by default. As every
   mix value (ADR-0009 section 3) it is saved and has no undo step. The model
   refuses it on MIDI and instrument tracks, whose source is not audio.
2. **Place.** Source, trim, phase, high-pass, low-pass, inserts, fader. A
   trim before the filters and inserts is what sets the level a compressor
   sees. A change glides; the default is bit-exact. Playback, render in place
   and the offline bounce run the one `dsp::TrackInputStage`.
3. **Wire and file.** `SetMix`, `AddTrack` and the undo window carry
   `"input_stage"` only when not the default. A session of format 38 opens
   with every stage neutral. `track.trim`, `track.polarity.toggle`,
   `track.hpf.set` and `track.lpf.set` are staged tools for the mix agent.
4. **One word.** Trim, phase and filters reach the audio thread as one packed
   64-bit atomic, so a block never runs with half of a change. The word also
   moves with a track that changes row: until now a reordered track kept
   its new row's old filters until the next mix edit.
5. **Printed audio.** A frozen track's file was rendered through the strip
   top, so the engine plays it with a neutral word and the strip's controls
   are refused until it is unfrozen. Commit sets trim, phase and filters to
   neutral in its own compound, since they are in the print; Undo brings the
   playlist and inserts back but, as for every mix value (ADR-0009 section
   3), not these. Process Selection prints a part of a track whose rest still
   needs them, so it is refused, saying so, while any of them is in. The
   bounce renders the strip once, frozen or not.
6. **Clip gain line.** `view.clip_gain_line` (Edit > Clip, on by default, not
   saved) shows the line and its value on every clip; off, only a clip whose
   gain was changed shows it. With the Smart Tool or the Grabber the line is
   a grip where the waveform is 40 px or taller. The line runs through zones
   other gestures own, so a press within 2.5 px of it waits: up or down
   changes gain, a click or a sideways drag is what it was before. A press
   inside a selected range changes the range alone (`range_clip_gain`, with
   its 5 ms ramps), one on a picked clip every pick, else the clip; Ctrl is
   fine. One drag is one undo step.
7. **Marked point.** Interface state of one session: set by a click on a
   ruler, a press that begins a time selection and a time typed in the
   counter; not by picking up a clip. While a clip or range moves, a line
   with the time runs at its start and another where it was grabbed. Within
   8 px of the mark the start is caught; outside Grid so is the grabbed
   point. Shuffle and Spot are not affected. Ctrl and Alt together place the
   clip freely, off the grid too; alone each still copies.
8. **Controls.** The Edit header shows the whole row from Jumbo (170 px); from
   Medium (60 px) ø, HP and LP, with a right-click for the trim, knobs and
   slopes. Below 60 px there is no room beside R I S M; the commands and the
   Mix strip still reach them.

## Consequences

The In and Out chips of an audio header are narrower from 60 to 170 px. A
clip cannot be dragged straight down to another track by a press exactly on
its gain line. EQ and a compressor built into the strip are the next step and
need a decision of their own (CPU class for every track, ADR-0011).
