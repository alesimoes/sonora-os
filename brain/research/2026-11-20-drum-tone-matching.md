# Kick and snare tone matching from a reference recording (ai.tone_match_drums)

Date 2026-11-20. One web search plus a read of main; nothing was run. Feeds
`planning/plans/ai.tone_match_drums.md`. Companion of
`2026-11-20-guitar-tone-matching.md` (PR #1067).

## Verified (sources below, or read in our tree)

- `StemSeparator` (`common/stems/include/sonora/stems/stem_separator.h`) has
  kinds Vocals/Drums/Bass/Other/Harmonic/Percussive; no Kick or Snare kind.
  HPSS baseline on main; ML backend is `logic.stem_split.rest` (todo).
- Natives with parameters a search can drive: `gate` (attack, hold,
  hysteresis, key HPF/LPF, expander mode), `transient` (attack, sustain,
  speed, gain), `compressor` (attack, knee, detector, auto makeup...), `eq`,
  `saturator`, `tube`, `fet`, `multiband`.
- LarsNet (Mezza et al., Politecnico di Milano, 2023) separates a stereo
  drum mix into kick, snare, toms, hi-hat, cymbals with one U-Net per stem,
  trained on StemGMD (103,500 clips). Paper CC BY 4.0. A third-party plug-in
  that runs it states the **weights are CC BY-NC 4.0** (non-commercial).

## Supposed (measurement or check that settles it)

1. Weights licence of LarsNet is CC BY-NC (seen only second-hand). Settle:
   researcher reads the licence file of the official repository. Until then
   no drum-level ML model is planned for the image (ADR-0066 manifest).
2. That a classical isolation (onset detection on the Percussive HPSS stem +
   band split: kick < 150 Hz, snare 150 Hz-10 kHz with broadband noise) gives
   per-hit features within 1.5x tolerance in a dense mix. Settle: synthetic
   kick/snare mixed with synthetic bass/guitar/cymbals at -6 dB, feature
   error with and without the mix.
3. That averaging the 8+ cleanest hits (least overlap with other onsets)
   is stable enough for decay times (kick bleed from bass). Settle: same
   synthetic suite, vary hit count 4/8/16.
4. That the metric correlates with the owner's ear. Settle: ABX in
   `planning/FINAL-ACCEPTANCE.md`.
5. That CMA-ES over ~14 parameters (gate, transient, comp, EQ, saturator)
   converges in < 60 s on a 20 s DI clip. Settle: researcher times it.

## Sources

- [Toward Deep Drum Source Separation (arXiv 2312.09663)](https://arxiv.org/abs/2312.09663v3)
- [LarsNet project page](https://polimi-ispl.github.io/larsnet)
- [LARS plug-in (states weights licence)](https://github.com/EdoardoMor/LARS)
