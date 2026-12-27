# ADR-0360 — Vocal pitch editor: one pitch-synchronous render along a continuous contour, edits kept beside the copy; the live tuner is repaired, not rebuilt

- Status: **Proposed**, 2026-12-07 (accepted with its contract PR, plan
  `planning/plans/time.pitch.vocal_editor.md`).
- Proposed by: architect, from the owner's request (2026-12-07): the vocal
  pitch plugin clicks and flickers; rebuild it as a note editor that analyses
  the take, corrects it, keeps or adds vibrato, sounds natural and leaves the
  corrected audio saved.
- Builds on: ADR-0143 (pitch editing is an offline render into a copy),
  ADR-0011 (native suite, classical DSP, CPU classes), ADR-0077 (tuner
  evaluation on real voices), ADR-0247 (session key), ADR-0358 (reference set
  of used audio), ADR-0008 (neutral modules).
- Amends: ADR-0143 section 3 (tracker, plan pieces) and section 4 (shifter
  used by the editor); asks an amendment of ADR-0358 section 2 (see 6).
- Amended by: ADR-0398 (notes in time, limits, new vibrato, listening).

## Summary

- 1: two products stay apart. The live tuner (`plugins/native/tuner`) is a
  monitoring aid and gets fixes for its measured click sources. The result
  that is "saved in tune" always comes from the offline editor.
- 2: analysis in `common/pitch`, neutral: pYIN for f0 (moved from
  `plugins/analyze/src/vocalglue`), pitch marks by dynamic programming,
  notes cut on the vibrato-free centre of the contour, key from the session
  or from the notes with a confidence.
- 3: an edit is a **target contour**, continuous in value and slope, built
  per note from centre, drift, vibrato, transition and optional added
  vibrato. No constant-shift pieces.
- 4: the render is **one pass of time-domain pitch-synchronous overlap-add**
  over the whole region, behind a new `ContourShifter` seam. Where the
  target equals the source the output is the source, sample for sample:
  there is no crossfade between "shifted" and "dry" anywhere.
- 5: wire: a new verb `tune` of `sample.edit` with a per-note grammar
  (`contracts/api/include/sonora/api/pitch_tune.h`), capability
  `pitch.tune`. No protocol bump, no session format change.
- 6: the take is never written. Each Apply renders a new copy **from the
  original** and writes the edit list in a sidecar beside it, so a later
  session edits the same notes again instead of tuning tuned audio. The
  original named by a sidecar counts as used audio.
- 7: objective artefact tests (seam, pitch continuity, identity, note flap)
  written first and expected to fail on today's code.
- 8: acceptance (owner, 2026-12-08): the fail-first tests plus the owner's
  judgement on their own takes. No comparison with any other editor. The
  dataset figures are targets, measured without blocking delivery.
- 9: where the design is weakest (resynthesis first, then tracking) and
  what replaces each part behind its seam.
- 10: what the live tuner can and cannot match without look-ahead.

## Context

Reading the code (file:line in the plan, section 1) gives two independent
families of clicks.

Live tuner. vocadito figures already in `brain/research/native-tuner-eval.md`
(medium range): raw pitch accuracy 0.917, voicing recall 0.941, voicing false
alarm 0.114. So on a real voice about 8 % of voiced frames carry a wrong
pitch, 6 % are dropped and 11 % of unvoiced frames are called voiced. The
processor turns each of those into an audible event: a dropped stretch longer
than 60 ms ends pitch-synchronous reading with a jump of up to one period and
cuts the correction in one grain; a wrong period makes grains that are not
one cycle; the note is chosen from the instantaneous pitch, so a vibrato
wider than the 0.65-semitone hold flips the target at the vibrato rate. The
suite does not see it: its signals are steady synthetic tones.

Offline render (ADR-0143). A drift or vibrato edit is cut into 50 ms pieces
of constant shift; each piece is rendered by its own Rubber Band instance and
joined to its neighbour by a 5 ms linear crossfade. Two instances have
unrelated phase, so every join is a partial cancellation: an amplitude dip up
to twenty times a second, on top of a pitch staircase. The tracker behind the
editor is plain YIN without continuity, so octave slips become notes and
corrections. A second edit analyses the already-shifted copy.

The hard constraints: nothing here runs on the audio thread except the live
tuner, which keeps its rules; the take is never lost (the original file is
never opened for writing and must not become "unused"); `common/pitch` takes
no platform header.

## Decision

### 1. Two products

The live tuner is kept, class C, classical, and repaired (plan group A):
voicing with hysteresis, a period that is accepted only when it is
continuous with the last or has persisted, the note chosen from a smoothed
centre with a minimum dwell, and a release that stays pitch-synchronous
until the correction has eased to nothing. It is documented as a tracking
and monitoring aid. It is not the editor's engine and shares no state with
it. Cost later: two pitch paths to keep; accepted because their constraints
differ (a causal 20-30 ms budget against whole-file look-ahead).

### 2. Analysis (off the audio thread, `common/pitch`, standard C++17)

1. **f0:** pYIN (Mauch and Dixon, ICASSP 2014), the implementation already
   written from the paper in `plugins/analyze/src/vocalglue/pyin_track.*`,
   moved unchanged to `common/pitch` (a refactor PR of its own) and used by
   the editor and by Vocal Glue. 5 ms hop. The Viterbi path removes isolated
   octave and voicing errors, which is what the staircase and the false notes
   come from. `YinTracker` stays for callers that have it.
2. **Pitch marks:** one mark per glottal cycle in voiced stretches, chosen by
   dynamic programming over candidate peaks of the signal low-passed near
   1.5 x the local f0, with a cost for departing from the pYIN period and a
   reward for peak height (the class of method in the published TD-PSOLA
   pitch-marking literature; written from the papers, no code taken). In
   unvoiced stretches marks are laid at a fixed 5 ms. Output: `PitchMarks`
   (sorted sample positions, a voiced flag per mark).
3. **Notes:** segmentation runs on the **centre** contour (the track smoothed
   by two 200 ms boxes with odd reflection at the ends, as
   `vocalglue/vibrato.cpp` does), so a vibrato never splits a note. A note
   starts at a voiced onset, at an energy onset inside a voiced run, or where
   the centre has moved 60 cents and stays for 40 ms; notes shorter than
   80 ms join a neighbour. Each note carries median, drift, vibrato depth
   and rate, and its transition spans.
4. **Key:** the session key (ADR-0247) when set. Otherwise a duration-weighted
   pitch-class histogram of the notes against major and minor profiles, with
   a confidence; below 0.5 the editor stays chromatic and says why
   (ADR-0313's rule). A new pure function in `common/pitch`: the estimator
   in `plugins/analyze` depends on analyze headers and stays there.

### 3. The edit is a target contour

Per note the source contour is split into centre, vibrato (contour minus
centre) and what is left. The target, per 5 ms frame, is

    target = note_target + drift_scale * (centre - median)
           + vibrato_scale * vibrato + added_vibrato

- `note_target = median + correction * (degree - median) + shift`.
- Transitions: between two notes the target follows the source's own glide,
  re-anchored to the two targets over `transition_ms`; the default keeps the
  singer's timing. The contour is continuous in value and slope everywhere
  (raised-cosine joins); frames of unedited notes and all unvoiced frames
  have target = source exactly.
- Added vibrato: a sine of `rate` Hz and `depth` cents starting `delay` ms
  into the note and growing over `attack` ms; deterministic, no random part.
  Its amplitude and timbre modulation come for free: the harmonics move
  under formants that stay.
- Defaults ("natural"): correction 100 % of the centre, drift 50 %, vibrato
  100 % kept, transitions kept, nothing added.
- A deviation larger than 200 cents from the centre is a tracking fault, not
  vibrato, and is not scaled.

One pure function `target_contour(analysis, edits)` in `common/pitch`; the
editor draws exactly what the engine renders.

### 4. Render: one pitch-synchronous pass behind `ContourShifter`

    class ContourShifter {
        virtual bool render(const Planar& input, uint32_t rate, const PitchMarks& marks,
                            const RenderCurves& curves, Planar& output, std::string& why) = 0;
    };

`RenderCurves` holds, per 5 ms frame, the pitch ratio (target over source),
the formant ratio and the gain. The implementation is TD-PSOLA (Moulines and
Charpentier 1990) offline: synthesis marks are laid along the target period,
each takes the grain of the nearest analysis mark (two-period window scaled
to the local period), formant ratio resamples the grain, gain is a ramped
curve.

Invariants, each a test:

- **Identity:** where ratio, formant ratio and gain are 1 for longer than
  two periods, output equals input sample for sample; synthesis marks
  re-lock onto analysis marks there. Entering and leaving an edited note is
  a pitch glide inside one signal, never a mix of two.
- **Length:** output length equals input length; nothing ripples.
- **Unvoiced:** copied through; a formant or pitch edit does not touch
  consonants and breaths.
- **Range:** +-700 cents per frame is rendered; beyond it the request is
  refused with the reason (the editor warns from +-500).

Rubber Band stays behind the existing `PitchShifter` seam for the `pitch`
verb (older clients, material that is not one voice). The editor stops
using it. Its gain steps (hard edges at a note's ends) are ramped in the
same PR.

### 5. Wire

`sample.edit` gains the verb `tune` (ADR-0143 section 2 precedent: a verb is
not a command, so no `command.h` entry and no protocol bump). PARAM is a
space-free note list parsed and printed by `api/pitch_tune.h`:

    n=START:END:TARGET:CORR:DRIFT:VIB:TRANS[:FORMANT[:GAIN[:VRATE:VDEPTH:VDELAY:VATTACK]]];...

frames relative to the original region; TARGET in cents from A4 (the degree,
shift included); CORR, DRIFT, VIB in percent; at most 512 notes and 48 KiB,
below `kMaxText`. The engine computes contour and marks itself from the
original audio with the same `common/pitch` code, so no contour crosses the
wire and a client cannot send a curve the engine cannot check. Capability
`pitch.tune` in `Hello::capabilities`, present whenever `common/pitch` is
built (it has no optional dependency). Refusals as ADR-0143 section 5.

Ranges fixed by the contract PR (slice C1): TARGET -4800..4800 cents; CORR
and DRIFT 0..100; VIB 0..200; TRANS 0..1000 ms (0 keeps the singer's
timing); FORMANT -700..700 cents; GAIN -48..12 dB to 0.01 dB; VRATE 0..12 Hz
to 0.01 Hz, VDEPTH 0..200 cents (a depth needs a rate), VDELAY and VATTACK
0..5000 ms. The four added-vibrato fields come together or not at all; the
optional groups are omitted from the end while zero, so the printed form is
canonical. The common/pitch seams of sections 2-4 and 6 (`marks.h`,
`analysis.h`, `target_contour.h`, `contour_shifter.h` with
`FakeContourShifter`, `tune_sidecar.h`) land in the same PR, with stub
sources for the D slices; `common/pitch` gains the edge to `common/json`
for the sidecar text.

### 6. Storage: never the take, always from the original, edits beside the copy

- Apply renders `Audio Files/<track>_pitch_NN.wav` (exclusive create, synced
  with its folder) and submits one Compound (AddSource, SetRegionSources):
  one undo, as today.
- Beside it the engine writes `<track>_pitch_NN.tune.json` (temporary name,
  fsync, rename): the original source's path and frames, the note list as
  received, the schema version. Written before the Compound; a sidecar
  without its WAV is ignored.
- Opening the editor on a region whose source has a sidecar loads the
  **original** audio and the saved notes. The next Apply renders from the
  original into the next `NN`. Tuned audio is never tuned again.
- **ADR-0358 section 2 gains a rule:** a source named as the original by the
  sidecar of a used source is used. A sidecar that does not parse makes the
  scan refuse, naming it (as its rule 4). Without this the original take
  becomes unreferenced once the undo history is gone and "remove unused
  audio" would move it to the trash. This is the part of the design a take
  depends on; it lands in the same PR as the first sidecar written.
- No session format change and no new Operation. Cost later: the link lives
  in a file beside the audio, not in the model; a session copied without its
  sidecars keeps its sound and loses only the ability to re-edit.

### 7. Tests that must fail first

Written before the fixes, run on main by the tester, numbers pasted in the
PR. A test that passes on main is wrong and comes back to the architect.

| Test | Signal | Metric | Bar |
|---|---|---|---|
| seam | vowel synth, 220 Hz, 6 Hz +-40 cent vibrato, vibrato scale 0 | RMS envelope (2 ms frames) against the input's | within +-1 dB everywhere |
| pitch continuity | same | step of the output's f0 between 5 ms frames | below 8 cents |
| gain edge | steady sine, one note at -6 dB | largest sample-to-sample step against the sine's own | ratio below 1.5 |
| identity | any, an edit on one note | output minus input outside the note and its transitions | below 1e-6 |
| tuner release | shifter driven directly, steady tone, aligned then not, 8 phases | envelope dip and second-difference peak at the change | within 1 dB, ratio below 2 |
| tuner note flap | tone 35 cents sharp, 5.5 Hz +-70 cent vibrato, chromatic | median output pitch per vibrato cycle | within 20 cents of one note |
| tuner period guard | follower fed T, T/2, T/2, T | period handed to the shifter | never T/2 |
| real voice (operator, not CI) | vocadito, VocalSet through `native_tuner_eval` | clicks per minute by the envelope-dip detector | reported before and after |

### 8. Acceptance: the fail-first tests and the owner's ear (owner, 2026-12-08)

Amended the same day it was written. The owner first asked for "equal to or
better than" a reference editor, then decided: no comparison against any
other product; "we need to build it and I will say if it is good or not; it
works on the recorded take". The paired renders and the blind test are
removed. No other editor's audio is rendered, measured or stored.

Acceptance is two things:

1. The fail-first tests of section 7 pass (they gate the PR).
2. The owner, on their own recorded takes, says it is good.

The figures below stay as **targets**, measured on vocadito and VocalSet
(CC BY 4.0) by an operator when the machine is free. They tell us where to
work next; they do not block a PR or the first usable editor.

| Area | Metric | Target | Today |
|---|---|---|---|
| Tracking | raw pitch accuracy, 50 cents (vocadito) | >= 0.97 | 0.917 (YIN) |
| Tracking | octave errors: raw chroma accuracy minus raw pitch accuracy | <= 0.005 | not stored |
| Tracking | voicing recall / false alarm | >= 0.95 / <= 0.08 | 0.941 / 0.114 |
| Tracking | median absolute error on correctly tracked frames | <= 5 cents | not measured |
| Notes | F-measure, onset within 50 ms and pitch within 50 cents, against vocadito annotator 1 | >= 0.90 x the F of annotator 2 against annotator 1 | not measured |
| Artefacts | clicks per minute (envelope-dip and second-difference detector) after Correct with defaults | 0 | not measured |
| Artefacts | identity outside edited notes | <= 1e-6 | n/a |
| Result | centre of each rendered note against its target | within 3 cents | not measured |
| Naturalness | spectral-envelope distance, edited against source, per note | <= 1.5 dB | not measured |
| Naturalness | harmonics-to-noise ratio, edited against source, per note | within 1 dB | not measured |
| Naturalness | kept vibrato: rate / depth against the source | within 0.1 Hz / 10 % | not measured |


The published figure the tracking target is set against: a neural tracker
reaches 0.98 raw pitch accuracy on vocadito with a 0.31 false alarm
(`brain/research/native-tuner-eval.md`). The vocadito f0 annotations were
seeded by pYIN and corrected by hand, so the set flatters pYIN.

### 9. Where this design is weakest

Said plainly, in the order of risk.

1. **Resynthesis is the weakest choice.** Pitch-synchronous overlap-add is
   expected to sound right for corrections up to about 200 cents on a dry,
   clean voice, and to lose it in four cases: shifts beyond 300-400 cents
   (repeated or dropped cycles turn hoarse or hollow); breathy voice (the
   noise between pulses is repeated with the cycle and turns metallic);
   creak and irregular phonation (no stable mark exists); and takes with
   room sound or bleed (anything that is not the one voice is chopped at
   the voice's period). This is an expectation from the literature, not a
   measurement. The mitigations, taken only when the owner's judgement or
   the targets ask for them, all behind the same `ContourShifter` seam:
   - *first follow-up:* split each voiced frame into a periodic part and an
     aperiodic residual (published harmonic-plus-noise decomposition);
     only the periodic part is re-pitched, the residual is copied through
     in time. This addresses breath and part of the bleed case and keeps
     identity at ratio 1.
   - *if large shifts sound wrong:* a parametric source-filter
     render for notes beyond 300 cents only (WORLD's analysis and synthesis
     are published and BSD-licensed; cost near real time per core), joined
     to the rest in unvoiced gaps; or Rubber Band's finer engine with
     formants preserved, which the repository measured as the best formant
     option for wide shifts.
   - *last:* a neural vocoder. Code exists under free licences, but the
     published weights rest on non-commercial or unclear data
     (`brain/research/2026-11-20-open-models-licences.md`); we would have to
     train on CC BY voices ourselves, and it gives no identity where
     nothing is edited. Not planned.
2. **Tracking.** pYIN is a 2014 method. The published state of the art is
   neural, and none of its weights can ship (same research file). pYIN may
   miss 0.97 on voicing false alarms, creak and soft onsets. Free options
   offline, by cost: more candidate generators feeding the same Viterbi
   (SWIPE', Harvest: published, the second with BSD code; a few seconds per
   minute of audio); then a tracker of a published architecture trained by
   us on CC BY voices with exact f0 from re-synthesis, living in
   `plugins/analyze` behind `PitchTracker` (ADR-0011 keeps learned code out
   of `common/pitch`); minutes per take on one core for a full-size model,
   an assumption. The editor softens a miss: a wrong note can
   be fixed by hand, as in any note editor.
3. **Note segmentation** is rule-based. The published alternative is a note
   hidden Markov model over the pitch track; it replaces `note_centre.cpp`
   behind the same `VoiceAnalysis` if the owner finds the notes wrongly cut.
4. **Naturalness has no trusted objective metric.** The proxies of section 8
   catch damage, not beauty; the owner is the judge.

### 10. What the live tuner can and cannot do without look-ahead

It cannot match the editor, by construction, in what needs the future:

- **Which note is meant.** A scoop or a slide resolves 100-300 ms after it
  starts. A causal chooser either waits (the start of the note stays out of
  tune) or commits early (it pulls toward the wrong note and then jumps).
- **Centre against vibrato.** Separating them needs about one vibrato cycle
  on both sides (180 ms). Causally, the centre is known 100 ms late: either
  the vibrato is flattened or the correction lags.
- **Octave and voicing errors.** The editor's decoder uses the frames that
  follow; the tuner can only delay its decision, and every frame of delay
  is latency (20-33 ms today).
- **Pitch marks** placed with the whole note in view; **transitions** kept
  and re-anchored; **key** read from the whole take; **a wrong note fixed
  by hand**; **rendering from the original again**.

It can match, after group A: intonation of a held note (0.2 cents on the
suite's tones), formants at corrections up to about 100 cents, and absence
of clicks at note ends, breaths and dropouts. A "mix" mode with 50-100 ms
of reported look-ahead would recover part of the octave and voicing
advantage for playback; it is not in this plan and never applies while
tracking.

## Rationale

- The offline clicks come from joining separately rendered signals. Any
  design that still renders pieces and joins them keeps the fault and only
  moves it; one continuous render removes the join itself.
- A sung voice is one periodic source under a slowly moving filter, which is
  the case pitch-synchronous overlap-add was made for: the formants stay
  because nothing is resampled, a correction of tens of cents moves grains
  by a fraction of a period, and at ratio 1 it is exactly the input. The
  usual corrections are below 100 cents, where it is at its best.
- Offline, the weak point of the live shifter (pitch marks found causally
  from one peak) goes away: marks are placed with the whole file in view.
- Rendering from the original every time bounds the damage: however many
  times the owner returns to a take, the audio is one generation away from
  what was recorded.

## Consequences

- New neutral code in `common/pitch`: marks, note segmentation on the
  centre, target contour, renderer, key estimate, sidecar schema. pYIN
  moves there.
- `engine/pitch` gains the `tune` verb, the sidecar and the reference-set
  rule; `ui/pitch` gains the note controls (plan section 6). The `pitch`
  verb and Rubber Band remain.
- The live tuner's golden files change with its fixes and are regenerated;
  its quality bars stay.
- Polyphonic or unpitched material is refused by the editor as today.
- A render costs a pYIN pass and a mark pass over the region on the control
  thread, refused while recording (as ADR-0143). See Unverified 3.

## Alternatives rejected

- **Keep Rubber Band pieces, longer or equal-power crossfades, joins moved
  to quiet points.** Cheaper now. The joined signals are still unrelated in
  phase, so the dip becomes smaller and longer, not absent, and the pitch
  staircase stays. We would return to this ADR after the next complaint.
- **Rubber Band in one pass with a changing pitch scale.** Only its
  real-time mode takes one, and the repository's own measurement
  (`brain/research/2026-11-21-vocal-glue-harmony-followups.md`) found it
  applies a 5 Hz change in lumps with gaps.
- **A parametric vocoder (f0, spectral envelope, aperiodicity; WORLD is
  BSD-licensed).** Full freedom over the contour, but the voice is
  re-synthesised even where nothing was edited: unedited audio is no longer
  the take, and sung material gains a buzz the owner would hear as "not
  natural". Kept as the candidate if shifts beyond +-700 cents are ever
  wanted.
- **Our own phase vocoder with envelope correction.** More code than PSOLA,
  phase smearing on transients and consonants, no identity at ratio 1.
- **Rebuild the live tuner as the editor (real-time, look-ahead buffer).** A
  plugin cannot see the note that follows nor be re-edited, and its latency
  would be hundreds of milliseconds. It cannot give "saved, natural".
- **Edits in the session model (a PitchEdit object, new Operation, format
  bump).** The strongest link, at the price of a new member in the
  `Operation` variant (the known compile-time trap), replication and a
  format bump for data only the editor reads. Revisit if sidecars prove
  fragile in use.
- **The UI writes the edit document into the session folder and the command
  names it.** The engine owns the session folder (ADR-0018); a file written
  by another process is one more thing to validate and to race with.

## Unverified (researcher)

1. pYIN's accuracy on vocadito against YIN's 0.917 / 0.941 / 0.114 (it has
   never been run on the set). Settles: `native_tuner_eval` with the pYIN
   tracker, after the first editor; a figure under 0.95 is a follow-up and
   the architect is told. It does not gate the editor.
2. That dynamic-programming marks are stable on breathy, creaky and very
   low voices. Settles: mark jitter (deviation from the pYIN period) per
   voiced minute on VocalSet's breathy and vocal-fry takes; the exact
   references for the marking method are confirmed by the researcher before
   the slice starts.
3. Render time. Assumed below 2 s per minute of mono 48 kHz on the reference
   machine, which keeps the render synchronous on the control thread as in
   ADR-0143. Settles: a timed run on a 4-minute take; above the bar the
   render becomes a job with progress (an amendment).
4. That `sample.edit`'s line parsing carries a 48 KiB PARAM (ADR-0143
   Unverified 4 asked the same for 4 KiB). Settles: the contract test sends
   the largest list through the real parser; if it does not fit, the limit
   drops to what does and the editor applies per selection.
5. That PSOLA at +-700 cents is acceptable on real voices; the bar is set
   from listening on the owner's stems plus spectral-envelope distance
   (below 1.5 dB, the bar of the harmony research).
6. Whether the reference-set code of ADR-0358 (merged 2026-12-07) already
   reads sidecars in a way the new rule can extend; read before the slice.
7. Every target of section 8 is unmeasured; no number for this design
   exists yet. The targets are the architect's reading of the published
   figures; the note target needs the two annotators' agreement on
   vocadito computed first.
8. Section 9's ranking (where overlap-add loses) is from the literature.
   Settles: the owner's listening on their own takes.
9. Licences and published accuracy of the fallback trackers and renders
    named in section 9 (SWIPE', Harvest and WORLD's licence text, training
    data that is CC BY with exact f0), and the CPU cost of each, are from
    memory and the 2026-11-20 licence research; the researcher confirms
    them from source before any is adopted.
10. None of the click causes has been reproduced by a run: the owner was
   recording, so nothing was built. The ranking rests on reading the code
   and on the stored vocadito figures.

## Amendment, 2026-12-08: as integrated (slice D)

Each point changes the section it names; the code and its tests landed with
it in the vocal editor's PR, which follows the contract PR #1265.

1. **Section 2.3, the split test.** Notes are still cut on the centre, but
   the "moved 60 cents and stays 40 ms" test does not read the two-box
   centre: two 200 ms boxes spread a step over 400 ms. It compares the mean
   over one vibrato period before a frame with the mean after it, at four
   periods covering 4.5 to 7 Hz (145, 165, 190 and 220 ms), and takes the
   smallest difference: a vibrato nulls at least one of them, a step shows
   in all four. The centre's ends continue a vibrato by whole periods
   instead of a plain reflection. A note whose steady part is shorter than
   the boxes' reach (four half-boxes and a frame, about 200 ms without a
   vibrato) has its median as its centre and no drift: there the odd
   reflection doubled an end frame's error into the whole centre, and on a
   real take the correction aimed up to 80 cents past short notes (test
   `pitch_notes`, short arch).
2. **Section 4, the render is LP-PSOLA.** Plain TD-PSOLA moved single
   harmonics of the two-formant test vowel by 3 to 10 dB at +-100 and +-300
   cents. The grains are cut from the linear-prediction residual
   (autocorrelation method, Levinson-Durbin, 16 poles widened by a share of
   f0) and the overlap-added residual is filtered back by the same model
   (Moulines and Charpentier 1990, section 4); the formant ratio reads that
   model on a stretched frequency axis. Marks, windows, placement and the
   four invariants are unchanged. Worst harmonic error measured 0.9 to
   1.9 dB from 98 to 220 Hz, 4 dB and more from 330 Hz up (`psola_lpc.h`
   keeps the table). Where the synthesis marks must land on an analysis mark
   again, the remainder of a cycle is spread over the stretch; on a real
   take the render's own pitch error (output against input plus the planned
   shift, median over each note's steady part) stayed within 4.5 cents on
   every note, so the landing rule is kept.
3. **Section 6, the sidecar.** `original.path` is relative to the session
   folder: an absolute path or a `..` step is refused by the reader and the
   writer, so the editor, the next render and Remove Unused Audio never
   follow a file outside the session (`pitch_tune_sidecar`,
   `sample_edit_tune`). `notes` is no longer the PARAM as received: its
   frames count from `original.start`, the copy's first frame, so they stay
   right after the region is trimmed or split. The editor reads the
   original at `start + source_offset` for the region's length and moves
   the saved notes back by `source_offset`, keeping what a trim left of a
   cut note (`ui_pitch_take`); the engine renders from the same frames.
4. **ADR-0358 section 2** gains rule 9 (the original of a used tuned copy
   is used), written into ADR-0358 itself.

End to end on a synthetic sung phrase (`pitch_tune_end_to_end`: five notes
28 to 45 cents off, one of 130 ms) every note lands within 6 cents of its
target, no note edge is sharper than the input's, the take stays
byte-identical, and undo, redo, a second edit from the original and an edit
of a trimmed region give the same figures.
