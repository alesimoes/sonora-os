# Adaptive / dynamic master EQ: state of the art (short note)

Date: 2026-11-21. Author: architect. For plan `planning/plans/dsp.master_adaptive_eq.md`.
General techniques only; no proprietary algorithm is copied and no product is
named in code, assets or docs (ADR-0011).

## Verified (read in the source)

- Automatic resonance equalization as published research: a windowed dynamic
  attenuation on 0.5 s overlapping windows; resonances found by smoothing a
  ~400-band log-frequency power spectrum across frequency and subtracting the
  smoothed curve from the raw one (the "excess over local trend"); a network
  only predicts the attenuation amount. Grachten, Deruty, Tanguy, 2018,
  arXiv:1807.08636. Takeaway: "what is sticking out" = measured minus a
  frequency-smoothed version of itself, which is pure DSP; the learned part
  is optional.
- A granted US patent (adaptive equalization for an acoustic system) claims a
  dynamic gain from smoothed energy differences against a reference, the gain
  then smoothed in time and combined across frequency ranges. Generic
  ingredients (smoothed difference, time smoothing of the gain) are old art;
  we do not implement its specific claim set. USPTO 12185068.
- A Bark-scale 32-band dynamic EQ with FFT-magnitude resonance detection and
  dynamic thresholds is described in a ProQuest-indexed text (title/authors
  not confirmed).

## Supposed (textbook knowledge, not re-read for this note)

- Time-frequency trade-off: a window of N samples resolves about fs/N Hz
  (48 kHz, 2048 pts: 23 Hz; 1024: 47 Hz). Hop does not improve frequency
  resolution; it only sets how often the gain updates. "Every ms" decisions
  are possible (hop 1-5 ms) but each one still sees 20-40 ms of audio.
- ERB scale (Glasberg & Moore 1990) or 1/3 octave both give ~24-32 bands over
  20 Hz-20 kHz; below ~100 Hz a 2048-point window gives only 2-4 bins per
  band, so low bands need the longer window or larger smoothing.
- Applying a time-varying gain in the STFT domain causes time aliasing
  (circular convolution) unless the gain curve is smooth in frequency and
  zero-padded; a smooth per-band curve (<= +/-3 dB) keeps it far below audibility.
  A minimum-phase or parametric-filter bank avoids it entirely at the cost of
  phase change.
- Gain modulation faster than ~5-10 ms on low bands is audible as distortion
  (AM sidebands); attack/release per band must scale with band centre.

## Open measurements (for the researcher)

1. Time-aliasing level of the STFT gain path at +/-3 dB step changes per hop
   (target: below -90 dBFS residual on a sine sweep); settles STFT vs biquad bank.
2. CPU of 2048-point RealFft analysis + synthesis per 128-sample hop, stereo, on
   the reference machine (ADR-0011 §3.5 class C budget).

## Sources

- [Auto-adaptive Resonance Equalization using Dilated Residual Networks (arXiv:1807.08636)](https://arxiv.org/abs/1807.08636v1)
- [Adaptive equalization method and system for acoustic system (USPTO 12185068)](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/12185068)
- [ProQuest 3181406191 (Bark-scale dynamic EQ)](https://www.proquest.com/docview/3181406191)
- [Enhancing audio signals by nonlinear spectral operations (USPTO 7277550)](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/7277550)
