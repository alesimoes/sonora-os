# ADR-0327: Amendment to ADR-0011 §4 - real-time neural DSP for the drum Timbre stage; Voice is a fixed player

Status: Accepted (amendment; slice D0, 2026-11-20, plan
`planning/plans/ai.tone_match_drums_neural.md` §3). §3 (Voice) is the
recommended default and waits on the owner's veto (recorded in the handoff).

Amends: ADR-0011 §4.2 table row "Real time, fixed-architecture neural DSP"
("The amp captures. Nothing else without an amendment") and §3.3 (analog
character from physical models). Related: ADR-0325, ADR-0326, ADR-0152
(class E), ADR-0011 Amendment 3 (0-sample defaults).

## Summary

The row "Real time, fixed-architecture neural DSP" now reads: **the amp
captures, the Tone Match `.nam` models (ADR-0323), and the Tone Match Drum
Timbre stage**. Same rules: `common/dsp/neural` kernels only, feather
WaveNet or eco LSTM, everything sized in `prepare`, class E enforced at
load (eco or bypass on refusal), weights fixed for the life of the asset.
Voice is **not** neural at run time: it is a fixed onset trigger plus a
preallocated one-shot buffer player (a physical-model-family block whose
buffer is rendered offline from fitted modal parameters).

## Decision

1. Drum Timbre runs through `common/dsp/neural` under ADR-0011 §4.3 as an
   amp capture does. A general runtime in `process` stays refused.
2. The AI rule of §4.1 holds: the fit produces an asset and ordinary
   parameters the owner sees and can undo; no hidden processing.
3. Voice (reserved): onset detection (spectral flux, 64-sample hop,
   hysteresis, retrigger guard) and playback of a <= 1 s buffer, polyphony
   2, no allocation. Default blend 0 %. "Aligned" adds a 1.5 ms look-ahead,
   off by default, reported as latency (Amendment 3). Until slice D4
   merges, and only if the owner does not veto it, the stage is inert
   (`kVoiceAvailable = false`).
4. §3.3 unchanged for analog character: Shape's saturation and dynamics
   are our DSP; the network only adds timbre detail on top.

## Rationale

The drum Timbre net has the same size, kernels and worst case as an amp
capture, so the amp row's guarantees carry over without a new path. Voice
needs no network at run time at all, which keeps it inside class E with
eight instances.

## Consequences

- ADR-0011 §4.2 is read with this amendment; a further RT neural use
  still needs its own.
- D2 measures class E (p99.9 / max, quantum 128) for feather and eco, and
  with Voice on once D4 lands.

## Alternatives rejected

- Keeping drums on the native chain only (ADR-0311 as reserved): body
  pitch, modes and longer decay stay out of reach.
- Running the Voice synth live per hit: more CPU for the same sound as a
  pre-rendered buffer.
