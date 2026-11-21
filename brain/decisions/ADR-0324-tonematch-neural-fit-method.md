# ADR-0324: Tone Match neural fit - paired capture, unpaired fine-tune over a CMA-ES baseline, quality tiers

Status: Accepted (method; plugin-engineer slice N0, 2026-11-20, from the
approved plan `planning/plans/ai.tone_match_neural.md` §1.1 and §3.1,
architect sign-off 2026-11-20). Contract: ADR-0323.

Builds on: ADR-0004 (no black-box cloning of commercial plugins), ADR-0011
§3.3 (neural only for amp/cab), ADR-0309 (CMA-ES native chain), ADR-0321
(training pipeline, reproducibility). Research:
`brain/research/2026-11-20-neural-tone-match.md`.

## Summary

Three reference cases, three promises. **Capture** (DI + wet of the same
take): paired NAM-style training, the only "exact". **Isolated stem** and
**mix**: fine-tune a base model of ours without pairs, warm-started from the
ADR-0309 CMA-ES chain, which stays the baseline and the fallback; the result
is never worse than the chain. Quality is reported as **Exact capture /
Matched / Approximate / Not reached**, by measured gates, never by a better
word than the measurement.

## Decision

### 1. Cases and ceilings

| Mode | Input | Ceiling tier |
|---|---|---|
| capture | DI + wet of one performance | Exact capture |
| isolated | guitar-only stem + owner DI | Matched |
| mix | full mix + owner DI (separated) | Approximate |

### 2. Pipeline (offline: `training/` PyTorch, `sonora-analyze`)

1. Baseline: ADR-0309 CMA-ES chain on the owner DI -> score B.
2. Base model: nearest model of our base library by ADR-0309 FeatureSet
   distance.
3. Warm start: owner DI through the baseline chain is the teacher; distil a
   few hundred steps (MSE + ESR) so the network starts at B.
4. Fine-tune. Capture: paired ESR + multi-resolution STFT on the aligned
   pair (held-out 20 %). Isolated/mix: long-term multi-resolution STFT
   log-magnitude, differentiable ADR-0309 features (harmonics on sustains,
   level slope, crest, flatness), a light multi-scale adversarial term and a
   decaying teacher anchor.
5. Verify through the C++ kernel (the shipped path), score, keep the better
   of {neural, chain}; write report and card (ADR-0323).

Option (b) tone-embedding conditioning is deferred (`ai.tone_embedding`);
option (d) a differentiable native chain is rejected (same ceiling as
CMA-ES, a second implementation that drifts).

### 3. Never worse than the chain

The kept result is the one with the lower score; a report saying `kept:
neural` with a neural score above the baseline is refused by the parser
(ADR-0323 §6). Cancel and budget stop keep the best model only if it beats B.

### 4. Gates (starting values; tuned by the synthetic suite, amended here)

All on the region, loudness-normalised, 48 kHz.
- **Exact capture**: ESR <= 0.02 on the held-out 20 %; 1/12-octave spectrum
  <= 0.5 dB; H2..H7 each <= 1 dB; crest <= 0.5 dB.
- **Matched**: spectrum <= 1.0 dB; MFCC <= 1.5; H2..H7 each <= 2 dB,
  odd/even <= 1.5 dB; distortion slope <= 1.5 dB/10 dB; crest <= 1.0 dB,
  decay <= 15 %; fizz <= 1.5 dB.
- **Approximate**: ADR-0309 tolerances unchanged.
- A missed gate drops the tier one step, per feature, with the reason shown;
  below Approximate the verdict is **Not reached**. Isolated and mix are
  distribution-level matches (no aligned truth, no ESR); the help says so.
- HPSS isolation caps mix at Approximate; a bleed estimate caps it too.

### 5. Data and models

Base library trained by us: renders of our natives (ADR-0321), CC BY 4.0
DI corpora as input material, NC material only per machine for personal use
with the NC label propagated; nothing NC committed. Never trained on or
fitted to a commercial plugin's output (ADR-0004); a commercial recording
may be a reference for personal analysis, storing only its sha256.

### 6. Size and real time

Feather WaveNet by default; an eco LSTM/nano variant is always produced and
chosen when feather is refused at load (class E, ADR-0011 §3.5). Fit budget
Fast 10 min GPU / 45 min CPU, Best 30 min GPU, hard cap in the trainer.

## Rationale

Capture is the one case with a sample-level truth, so it is the only one
called exact. Starting the unpaired fit at the chain's score makes the
network a strict improvement or a no-op, never a regression.

## Consequences

Slice N1 implements §2-§4; N1d's known-truth synthetic suite sets the final
gate values by amendment; parity PyTorch vs C++ <= 1e-4.

## Alternatives rejected

Differentiable native chain (§2); zero-shot embedding model now (§2,
research grade); calling isolated/mix results "exact" (no aligned truth).
