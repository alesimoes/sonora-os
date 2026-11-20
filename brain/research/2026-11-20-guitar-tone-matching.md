# Guitar tone matching from a reference recording (ai.tone_match_plugin)

Date 2026-11-20. Desk research plus a read of main; nothing was run. Feeds
`planning/plans/ai.tone_match_plugin.md`.

## Verified (sources below, or read in our tree)

- Our native amp (`plugins/native/amp/include/sonora/native/amp.h`) is a
  capture player: parameters are only Bypass, Input, Output, Mix, Normalise.
  It has no gain/bass/mid/treble knobs; the "amp knobs" of a capture live on
  its card (ADR-0069) and are fixed at capture time. Any parameter search must
  therefore run over a chain of parametric natives around it: pre-EQ,
  saturator (`Drive, Shape, Mode, Focus, Tone, Mix, Output`), amp Input
  (drive into the capture), cab IR, post-EQ.
- `sonora-analyze tone` (ADR-0072) is on main (`plugins/analyze/app/cmd_tone.cpp`):
  31 third-octave bands + crest + HF flatness, weighted L2, <= 3 captures
  within 6 dB, residual EQ, "no captures installed" when none. Zero captures
  ship today (`ampcab.captures` doing).
- `StemSeparator` (ADR-0165) is on main with an HPSS baseline and kinds
  Vocals/Drums/Bass/Other/Harmonic/Percussive; there is no Guitar kind. The ML
  backend is `logic.stem_split.rest`, todo, licence research in
  `2026-11-15-stem-split-backend.md`.
- Literature: CNN estimation of the settings of a *known* distortion effect
  from its output reaches MAE < 0.05 on normalised knobs for 13 drive/fuzz
  effects (Comunita, Stowell, Reiss 2020/21), and stays low with the guitar in
  a mix of bass, keys and drums (EURASIP 2022). Both need the effect's own
  implementation to generate training data: exactly our case, since the
  chain is our own code.
- Blind extraction without the effect implementation (EURASIP 2024) combines
  system inversion with neural modelling; research grade.
- DDSP Guitar Amp (Yeh et al. 2024) fits an interpretable grey-box amp
  (preamp, tone stack, power amp, transformer) end to end to *one* amp with
  DI/output pairs; it is a modelling method, not knob recovery from a mix.
- NAM training needs paired input/output of the same device (a reamp of a
  known stimulus). A mixed recording gives output only, without the DI.

## Distortion: what defines it and what can be measured from output alone

| Feature | Measured how | From a mixed reference? |
|---|---|---|
| Static transfer curve (hard/soft knee, asymmetry) | needs input; from output only, its traces: odd/even harmonic ratio, intermodulation density | partially (harmonic ratios on sustained notes) |
| Harmonic profile vs input level | needs the DI; with the user's live DI through the candidate chain we measure ours exactly | ours yes, reference only as an average |
| Compression / sag (attack, release) | envelope crest, onset-to-sustain ratio per note, decay slope | yes, blurred by the mix bus compressor |
| Pre- vs post-gain EQ | not separable from output spectrum alone; separated by the level dependence of the spectrum (loud vs soft notes) | weakly |
| Noise / fizz | flatness and level above 5 kHz, between-note floor | yes if guitar is exposed |
| Cab/IR | fine spectral envelope 1/12 octave or cepstral (low quefrency) | yes, mixed with mic and room |
| Fine spectral resolution | 1/12-octave long-term spectrum, MFCC/mel stats | yes |

## Supposed (not established; measurement to settle it)

1. That an MFCC + 1/12-octave + harmonic-ratio + envelope distance correlates
   with "same distortion" by ear. Settle: owner blind ABX on 10 synthetic
   targets (FINAL-ACCEPTANCE).
2. That CMA-ES over ~12 chain parameters converges in < 60 s for a 20 s
   clip on our host. Settle: researcher times it on the synthetic suite.
3. That HPSS "Harmonic" or an ML "Other" stem is clean enough for the
   distortion features (it is for the spectrum per EURASIP 2022, unknown for
   harmonic ratios). Settle: synthetic target mixed with a free-licensed
   drum/bass loop, compare feature error with and without the mix.
4. That a saturator + one capture can reach a high-gain reference's harmonic
   profile at all. With zero captures installed it is a saturator-only chain:
   expected to fail for high-gain modern tones; we report the residual, never
   hide it.

## Sources

- [Guitar Effects Recognition and Parameter Estimation with CNNs (arXiv 2012.03216)](https://arxiv.org/abs/2012.03216v1)
- [Parameter extraction on instrument mixes (EURASIP 2022)](https://asmp-eurasipjournals.springeropen.com/articles/10.1186/s13636-022-00257-4)
- [Blind extraction of guitar effects (EURASIP 2024)](https://link.springer.com/article/10.1186/s13636-024-00330-0)
- [DDSP Guitar Amp (arXiv 2408.11405)](https://arxiv.org/html/2408.11405v1)
- [Differentiable tone stack (DAFx24)](https://dafx.de/paper-archive/2024/papers/DAFx24_paper_58.pdf)
- [Differentiable black/grey-box nonlinear effects survey (arXiv 2502.14405)](https://www.arxiv.org/pdf/2502.14405)
