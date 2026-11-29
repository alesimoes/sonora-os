# Tone parameter predictor, guitar head: the ship gate did not pass (2026-11-29)

Plan `ai.tone_match_predictor` P5, ADR-0310 §7. Measured, not estimated.
Outcome: **not passed; no model is in `plugins/native/models/manifest.json`**,
and `tonematch --warm-start auto` reports `warm_start: none (no model)`.

## What ran

    cmake -S . -B build-predictor -G Ninja -DCMAKE_BUILD_TYPE=Release -DSONORA_WITH_ONNX=ON
    cmake --build build-predictor --target sonora-analyze
    SONORA_ANALYZE=build-predictor/sonora-analyze \
      tools/train.sh predictor all training/configs/predictor_guitar.json --workers 14

Machine: the owner's workstation (16 threads), CPU only, torch 2.15.0, the
host's ONNX Runtime. Config sha256 `b5371665ffb1...`, seed 20261129, commit of
the trainer `ebe7d1189` and after. Output in
`training/out/predictor/param_predictor_guitar-b5371665ffb1/` (not committed).

## Data and fit

- 24 000 training rows (16 seeded synthetic clips x 1 500 settings) and 1 600
  validation rows (4 other clips x 400), all rendered through Sonora's native
  guitar chain by `sonora-analyze render-batch`, measured as a reference
  (48 kHz, HPSS, no note hint). No third-party audio or weights.
- MLP 129 -> 256 -> 256 -> 14 + 14, 106 268 parameters, 426 877 bytes.
- Export against PyTorch: largest difference 2.4e-7 (bar 1e-4).
- Validation mean absolute error, normalised: **0.206**; always answering the
  middle of the box scores 0.269.

| Row | Error | | Row | Error |
|---|---|---|---|---|
| saturator.mode | 0.012 | | eq.bell1_freq / gain | 0.247 / 0.248 |
| saturator.drive | 0.119 | | eq.bell2_freq / gain | 0.251 / 0.243 |
| saturator.shape | 0.172 | | eq.bell3_freq / gain | 0.241 / 0.245 |
| saturator.focus | 0.173 | | eq.bell4_freq / gain | 0.250 / 0.246 |
| saturator.tone | 0.227 | | (blind guess, uniform) | 0.250 |

The head learned the saturator. It learned nothing about the EQ: every EQ row
is at the blind-guess error.

## Gate

50 held-out targets (5 clips and settings no training row used) x 3 generator
seeds = 150 pairs, budget 400, the product's pipeline for both runs.

| Figure | Value | Bar |
|---|---|---|
| Median saving of evaluations to the search's own final verdict | **0.0 %** | >= 30 % |
| Pairs ending with a worse verdict | 0 of 150 | 0 |
| Pairs that ran without the model | 0 of 150 | 0 |
| Final verdict of the search alone | red in 150 of 150 | |
| Beside the bar: median saving to the search's own final cost | 11.9 % (64 of 150 never reached it) | |
| Beside the bar: final cost, warm minus off | median -0.84 on about 31.8; lower in 86 of 150 | |

The model was loaded and used in all 150 pairs (`warm_start: model
param_predictor_guitar/b5371665ffb1`), one query took 0.013 ms.

## Why it did not pass, and what is missing

1. **The verdict cannot show a saving on these targets.** The search alone
   ends red on every one, with and without the warm start, so "evaluations to
   the final verdict" is 1 for both runs. The targets are the chain's own
   renders, so a red ending means the search does not find its own settings
   in 400 evaluations as it is judged. Not determined: whether the chain at
   the true settings scores green at all (the reference is measured after
   HPSS and without the note hint, the candidates with the hint and without
   HPSS). That is a question for the search's owner before any head can pass
   this gate; `predictor-gate` can answer it with one more column.
2. **The EQ rows carry no information.** Two causes that do not need more
   data to name: the runtime layout (`param_mlp_v1`) has one output row per
   plug-in parameter, so the pre-EQ and the post-EQ share their rows and the
   prediction for one is written into both; and the four bells are
   interchangeable, so a bell's frequency has no single right answer. A
   per-dimension layout (an amendment of ADR-0310, its owner's to make) and
   targets with the bells in a canonical order are the next step. More rows
   of the same kind will not fix either.
3. The plan's 10 real reference regions of owner material were not measured;
   there were none to measure with.

The small gain in final cost is real but is not what the gate asks, and it is
not claimed as a pass.
