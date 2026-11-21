# ADR-0326: Tone Match Drum fit - Shape, Timbre and Voice over a CMA-ES baseline; blend allowed

Status: Accepted (method; slice D0, 2026-11-20, plan
`planning/plans/ai.tone_match_drums_neural.md` §1, §3.1). The Voice part
(§4) is the default pending the owner's veto (handoff, "waits on the
owner"); if vetoed it is struck and slice D4 is dropped.

Builds on: ADR-0309, ADR-0324 (the guitar method this re-aims), ADR-0325
(contract), ADR-0327 (real-time scope). Amends the reserved ADR-0311 ("no
replacement, no triggering") for the narrow case of §4.

## Summary

A drum fit runs offline: hits -> ADR-0309-style CMA-ES baseline over the
natives (score B, warm start, fallback) -> **Shape** fit by gradient through
a differentiable twin of our own Shape DSP -> **Timbre** fit of a feather
WaveNet with hit-synchronous unpaired losses (paired ESR + MR-STFT in case
C) -> optional **Voice** fit (modal + noise + transient synth to the averaged
reference hit, then blend gain/delay/polarity) -> **Verify through the C++
plugin path**. The result kept is the best of {neural, chain}; it is never
worse than B. Tiers and cases are ADR-0324's with the drum gates of
ADR-0325 §1.

## Decision

### 1. Cases

C capture (the owner's raw track and the print of the same hits: paired,
sample-level, Exact capture), S isolated stem (Matched), M mixed song
(Approximate, ADR-0311 tolerances). The case's ceiling is ADR-0324's.

### 2. Stages

- Baseline: CMA-ES over `kick_profile()` / `snare_profile()`; seeds Shape.
- Shape: the twin is a training-time copy of the plugin's own DSP; drift is
  caught at Verify (the C++ render is the score) and by a parity test
  (feature distance below tolerance / 4).
- Timbre: ADR-0324 step 4 with per-hit aligned MR-STFT, envelope and
  feature terms; receptive field means it cannot add decay.
- Voice (§4), only when the owner turned it on for the fit.

### 3. Honesty

- Body f0 is a residual, never a pass, unless Voice took part and the case
  is S or C (ADR-0325 `drum_gates`). The window says "only Voice can reach
  it".
- Room, overheads, reverb and the mix bus are out of the metric. A hit
  overlapping a crash or bass onset is excluded, never averaged; fewer than
  4 clean hits ends with exit 1 and a region suggestion.
- With Voice the report carries the blend share so the owner knows what is
  his drum.

### 4. Voice: an audio-triggered blend (amends ADR-0311's "no replacement")

A one-shot synthesised from fitted parameters (never cut from the
reference), triggered by onset detection on the owner's own track inside
the plugin, **blended** (default 0 %) - never a silent replacement; the
owner's performance stays in the signal. No MIDI in or out, no sample
library. The owner's own one-shots may feed the same player later (option
c3 of the plan). Implementation is the last group (D4), after the veto
window.

## Rationale

For drums, processing cannot move tuning, add modes or lengthen a real
decay; only a fitted voice can. Shape is our own plugin's DSP, so a
gradient fit is verified by the C++ path, unlike the guitar chain where
CMA-ES was the ceiling.

## Consequences

- `training/drumtone/` (D1, D4) and `sonora-analyze tonematch-drum` (D1d)
  implement this; D0 only fixes the types.
- If the owner vetoes Voice: §4 is struck, `kVoiceAvailable` stays false,
  the Voice parameters stay inert in the state (ids are never reused).

## Alternatives rejected

- A per-hit generative network at run time: misses class E and the
  ADR-0011 rule (plan §3.1 option d).
- A one-shot cut from the record: stores record audio with bleed baked in.
- A general zero-shot timbre-transfer model: no cleared corpus; deferred to
  `ai.tone_embedding`.
