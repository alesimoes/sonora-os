# ADR-0381: AS Guitar Layer, a clean note-following layer synthesized from detected notes, rendered offline to a new track

Status: Accepted (rt-engineer for the architect, 2026-12-15; plan
`planning/plans/native-guitar-layer.md`). Owner request, 2026-12-15.

## Summary

- §1: Distorted guitars lose note definition. AS Guitar Layer detects the
  notes of the guitar bus offline (onsets, pitch, duration, palm mute,
  confidence), lets the user review them, synthesizes a CLEAN plucked-string
  layer from the notes only (extended Karplus-Strong, `common/pluck`), shapes
  it toward a reference and renders it to a new track mixed under the guitar.
  No saturation, exciter or harmonic generation from the signal.
- §2: Notes are never MIDI. A pitch is Hz plus a semitone index from A4. The
  notes live in the analysis document and the render's sidecar only.
- §3: The document is plain data, `contracts/api/include/sonora/api/guitar_layer.h`,
  JSON schema `sonora.guitar_layer/1`: analysis output, the window's edited
  copy and the sidecar are the same document.
- §4: The analysis and the render run in `sonora-analyze guitar-layer
  analyze|render`, a child process the interface starts on the guitar bus's
  offline bounce, as Guitar Rebuild does (ADR-0379). Placing the render
  reuses `mix.plan.apply` (ADR-0307: AddTrack, the AddSource/PlaceRegion
  pair, AddBus, SetOutput), one Compound, one undo step. No engine command
  and no protocol version (amends the plan's `analysis.guitar_layer.*`).
- §5: Alternatives rejected: additive synthesis, an exciter, a MIDI track
  with an instrument, a real-time insert.

## Context

Owner, 2026-12-15: metal rhythm guitars recorded distorted smear their
attacks; producers double them with a clean layer that plays the same notes,
low in the mix, for definition. Doing that by hand means transcribing the
part. The plan asks for it automatically, with a review step, because a wrong
note is worse than a missing one.

## Decision

### §1 What it does

1. The guitar bus is bounced offline (the Mix Balance bounce host, as for
   Guitar Rebuild) and analysed on its mid (a stereo source is analysed as
   (L+R)/2; the layer is mono, panned as the source by its own bus).
2. Detection is non-causal: spectral flux with phase deviation on a
   pre-emphasised signal, peak picking with look-ahead and look-back,
   backtracked to the energy rise; per segment a harmonic-sum salience on a
   log spectrum with an octave check, the pYIN tracker of `common/pitch` on
   the low-passed signal for single notes, a root + fifth (+ octave)
   template for power chords, iterative salience peel-off for up to 4
   voices. A voice past the second of a chord is capped at confidence 0.5
   (`kLayerPolyConfidenceCap`). Offset: harmonic energy down 20 dB, or the
   next onset. Palm mute: decay rate and high-band ratio in the first 80 ms.
   Confidence: product of salience margin, pitch stability and onset
   strength.
3. A note under the threshold (default 0.6) is kept, muted; the render skips
   muted notes. Nothing is invented to fill a gap.
4. Synthesis: extended Karplus-Strong per voice (Thiran all-pass for the
   fractional delay, one-pole loss filter, pick-position comb, stronger
   damping for palm mute), a deterministic noise burst seeded by the note's
   index, every coefficient derived from Hz and seconds so 44.1, 48 and
   96 kHz agree. Then the low-cut, presence (2-5 kHz) and air (above 5 kHz)
   shelves fitted toward the target band energies, a static fizz gain so the
   5-9 kHz band never ends above the target plus the tolerance (default
   1.0 dB), and the level under the guitar (default -12 dB).

### §2 No MIDI

Sonora has no MIDI tracks. A layer of notes as MIDI would need an instrument
host and a MIDI track type for one feature. The notes are data of this
document, edited in the window and kept in the sidecar
(`Audio Files/<source> Layer.guitarlayer.json`), so the user can reopen and
re-render.

### §3 The document

`LayerAnalysis` holds the source, the rate and length, the notes
(`LayerNote`: span in frames, 1-4 voices of Hz + semitone, articulation,
confidence, muted, user_edited), the settings (`LayerSettings`) and, once
rendered, the file names (`LayerRender`). The decoder refuses, never clamps.
`apply_layer_threshold` sets `muted` only on notes the user did not edit.

### §4 Where it runs and how it lands

The rest of the analysis family (Tone Match, Mix Balance, Guitar Rebuild)
runs in `sonora-analyze` as a child of the interface; the engine has no
analysis worker pool, and adding one for this feature would put allocation
and file work in the engine process for no gain. The render writes the WAV
and the sidecar through a temporary name and a rename, so a failed render
leaves no partial file and the session untouched. The interface reads the
WAV header and sends one `mix.plan.apply`: AddTrack "<source> Layer",
AddSource with its PlaceRegion at the bounce's start, AddBus "<source> Layer
Bus" routed where the guitar plays, and the track routed into that bus.
One undo removes the track, the bus and the file reference. The file stays
on disk until the session's unused-media cleanup, as every render's.

### §5 Alternatives rejected

- Additive synthesis: costlier and less natural on the decay; KS gives pluck
  and damping from two filters.
- An exciter or harmonic generation from the signal: excluded by the owner,
  and it raises the fizz band the rule forbids.
- A MIDI track plus an instrument: no MIDI in Sonora (§2).
- A real-time insert: detection needs look-ahead of hundreds of ms and the
  review step; a later plan may add one.
- An engine command `analysis.guitar_layer.*` with a protocol bump (the
  plan's first draft): no engine state is involved; mix.plan.apply already
  places a rendered file as one undo step (ADR-0379 §6).

## Consequences

- Quality gates (plan §7) are tests: `dsp_guitar_layer_detect` (single notes
  and power chords recall and precision, palm mute, onset error),
  `dsp_pluck_synth` (determinism, rate independence, palm-mute decay) and
  `dsp_guitar_layer_shape` (shelves within 1 dB, fizz rule per 1 s window,
  re-analysis round trip, muted notes silent).
- Polyphony beyond power chords is shown but muted by default; its precision
  is reported, not gated.
- Nothing touches the audio thread.
