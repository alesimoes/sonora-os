# ADR-0313: Vocal Glue Harmony - a background layer from the singer's own voice, shifted offline

- Status: Accepted (contract, slice S1 / PR-A). Harmony half of PR-B
  implemented (see "PR-B amendment" and its follow-ups); the Seat half of PR-B is still to come.
- Date: 2026-11-20
- Plan: `planning/plans/ai.vocal_glue.md`
- Research: `brain/research/2026-11-20-vocal-glue-ai.md`
- Composes with: ADR-0004, ADR-0011 §4.1/§4.6/§5, ADR-0046, ADR-0066,
  ADR-0143 (offline `pitch::PitchShifter`, never from `process`), ADR-0312
  (sibling: Seat).

## Summary

- `sonora-analyze vocalglue harmony` shifts the lead's own audio, note by
  note, to scale degrees of a key (formants preserved, Rubber Band through
  the existing seam), with seeded humanise, and writes one new mono file
  per voice. The UI adds them as ordinary audio tracks under the lead, in
  one undo step. The lead's file is never written.
- **Neural voice synthesis and voice conversion are excluded**: model
  licences vary, a voice is a person's identity (consent), cloning a third
  party is forbidden (ADR-0011 §5), and a quiet layer gains nothing from
  them. MIDI-driven harmony and virtual singers are out of scope (owner).
- No real-time harmoniser now; a follow-up only if the owner asks after
  hearing this one. No protocol or session-format change.

## 1. Command

```
sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav
               --spec h.json --out-dir D
```

Exit codes as ADR-0046. Until PR-B the stub exits 1 `vocalglue: not
implemented`. No network.

## 2. Spec (`harmony_spec.h`)

- `KeyEstimate {tonic 0..11, mode major|minor, confidence 0..1}`; major and
  natural minor only in the MVP.
- `HarmonyVoice {degree_offset -7..+7, level_db -40..0 (default -12), pan
  -1..1 (+-0.4), humanise {timing_ms 0..30 (15), cents 0..25 (8),
  vibrato_scale 0..1.5 (0.6)}, formant_st -2..+2 (0), low_cut_hz 20..1000
  (200)}`. Formants are always preserved; `formant_st` only offsets them.
- `HarmonySpec {key, key_confirmed, seed, voices[1..4]}`.
- Presets: third above + sixth below (default), third above, thirds
  above+below, octave down + fifth, unison double.
- `degree_shift_semitones(key, note, offset, in_scale)`: the shift that
  lands a note `offset` degrees away in the key; a note outside the scale
  gets 0 and `in_scale` false.

## 3. Rules

- Confidence < 0.5 and not confirmed: Render refused
  (`harmony_render_allowed`). A wrong key makes wrong notes.
- Unvoiced segments and out-of-scale notes follow the lead in unison at
  -6 dB below the voice level, so sibilants never stack.
- The plan's +-9 semitone artefact limit is a default of the window's
  presets, not a schema bound: the octave preset needs 12 and the owner's
  ABX decides; the schema bounds the offset to one octave of degrees.

## 4. Seams (`vocal_glue.h`)

`NoteSegmenter` (lead -> `NoteSegmentation`, sorted non-overlapping
segments, voiced ones with a median pitch in fractional MIDI),
`HarmonyRenderer` (lead read-only, segmentation, spec, an injected
`pitch::PitchShifter`, `RenderProgress` with cancel -> one buffer per
voice). This adds the module edge `plugins/analyze -> common/pitch`.

## 5. Report (`vocal_glue_report.h`)

`pass: "vocalglue.harmony"`, schema 1: the spec as rendered, one plain
file name per voice (no directory part, so it can only point inside
`--out-dir`), the count of out-of-scale notes.

## Consequences

- A later learned key estimator or predictor ships with a manifest
  (ADR-0066), never downloaded; ADR-0314 holds the predictor.
- Render time on a 4-minute take is measured by the researcher in PR-B.

## PR-B amendment (Harmony half, 2026-11-20)

- **Notes: YIN, not pYIN** (superseded by the follow-ups amendment below).
  `YinNoteSegmenter` uses our own YIN tracker and note segmentation
  (`common/pitch`, ADR-0143 §3). The c4dm pYIN is GPL-2-only and stays out;
  `sevagh/pitch-detection` (MIT) was not needed.
- **Shifter: Rubber Band, GPL-2.0-or-later.** The packaged `librubberband`
  (trixie 3.3.0, runtime package `librubberband2`; Debian copyright: `Files: *  License: GPL-2+`; the `kissfft`,
  `speex` and `pommier` parts are BSD/zlib) is compatible with this
  GPL-3.0-or-later program. The analyzer compiles `engine/pitch`'s
  `rubberband_shifter.cpp` (one implementation, formants preserved, R3 when
  available) when pkg-config finds it. `common/pitch` has only the fake, which
  moves nothing, so a build without Rubber Band refuses `harmony` instead of
  writing copies. The ISO's package list now names it: adding
  `librubberband2` (trixie has no `librubberband3`) to the image: done in the package list. The measurements in the research note were taken on 4.0.0 (the dev host); trixie ships 3.3.0, whose R3 engine is unmeasured here.
- **Key from audio:** the mix (chroma, ADR-0066) and the singer's own
  pitch-class histogram vote; the rule is in `key_scale.h`. `harmony
  --detect-key` prints the estimate (and `needs_confirmation`) so a window
  can show it before the operator confirms or overrides. In `render` an
  unconfirmed spec uses the detected key; below 0.5 it is refused.
- **Output:** one mono Float32 WAV per voice with level and low cut baked in
  (pan stays in the spec, for the track), plus `<vocal>_harmony_preview.wav`
  (lead centred, voices at their pan) for listening. The lead's path is
  refused as a destination.
- **Not done: `vibrato_scale`.** (superseded below)

## PR-B follow-ups amendment (Harmony, 2026-11-21)

- **`vibrato_scale` is applied.** The seam stays constant-per-note, and it
  stays unchanged: Rubber Band's real-time mode, the only one that takes a
  changing pitch scale, was measured not to follow a 5.5 Hz change (lumps,
  gaps, no effect on a +-30 cent vibrato), so a curve API on the seam would
  have bought nothing. `vibrato.h` splits the note's f0 track into its slow
  pitch (two 200 ms boxes) and the deviation, reads the note's audio at the
  rate `2^((scale - 1) * deviation / 1200)` with a windowed-sinc interpolator
  (its ends pinned, so length and onset stay), and the usual formant-
  preserving shift runs on that. Measured on a +-30 cent, 5.5 Hz vibrato:
  scale 0 leaves 0.9-1.2 cents, 0.6 gives 17.8-18.4 (18), 1 gives 29.5-29.9,
  1.5 gives 43.9-44.1 (45), 2 gives 58.1-58.4 (60); through the real shifter
  0 / 1 / 1.5 give 1.0 / 29.2-29.7 / 43.6-44.1. The spec keeps 0..1.5.
  `NoteSegmentation` carries the pitch track (`contour_hop`, `contour_midi`,
  optional: without it the notes pass as they were).
- **pYIN, our own.** `PyinNoteSegmenter` (`pyin_track.h`) follows Mauch and
  Dixon (ICASSP 2014) from the paper: 100 thresholds with a Beta(2, 18)
  prior, a 20 cent pitch-by-voicing HMM, Viterbi. Two additions of ours,
  both measured: an octave cost of 0.25 per lag octave when several dips are
  under a threshold, and moving a long dip's mass to a dip at half its lag
  that is at most 0.05 less periodic (the threshold distribution cannot see
  both), with the dip's value taken at its parabola's bottom (a period
  between two samples reads 0.16 at the nearest lag). The analysis window is
  centred on the frame whatever the lag; YIN's fixed window puts the estimate
  up to 6 ms early, which alone left 5 cents of a 30 cent vibrato uncancelled.
  The command uses it; `YinNoteSegmenter` stays for comparison.
- **Formant error.** Rubber Band's options do not help: R3 with
  `OptionFormantPreserved` is the best of R2/R3, window and pitch options
  change nothing or worsen it (measurements in
  `brain/research/2026-11-21-vocal-glue-harmony-followups.md`). The bar of
  1.5 dB stays UNMET: 3.75-3.95 dB (narrow), 1.75-1.79 (wide), 2.9-3.2
  (Klatt cascade). A post-correction of the shifted partials against the
  lead's interpolated envelope, prototyped offline, reaches 0.84-0.90
  (wide), 1.9-2.1 (Klatt), 2.3-2.7 (narrow); it is not in the product: it
  needs a per-frame f0 for both signals and has only been tried on synthetic
  vowels.
