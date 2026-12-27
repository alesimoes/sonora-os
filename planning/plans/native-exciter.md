# Plan: native-exciter - AS Exciter, a parallel harmonic enhancer

Status: approved (assigned directly by the coordinator, 2026-12-27)
ADR: ADR-0411. Tier: pleno (difficulty M, risk med: one plugin).

1. Goal: the harmonic enhancer of
   `brain/research/2026-12-27-reference-gear-per-plugin.md` section 8.
2. Slice (dsp-engineer, one branch `feat/as-exciter`): `plugins/native/exciter`
   (DSP, descriptor, suite, behaviour test, quality bars, presets), registration
   (description, CPU class, editor tests), rack faceplate and hover help,
   help page and drawing, ADR.
3. Open, needs a build: compile, run `dsp_exciter` and `native_exciter`,
   confirm or correct the bars, generate golden files, bench CPU, then drop
   `EXPERIMENTAL`. Look at the faceplate (scene `mix-face-exciter`) for
   overlapping text.
4. Out of scope: removing the saturator's exciter mode (old sessions use it).
