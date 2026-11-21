# ADR-0323: Tone Match neural model - asset, plugin state, session storage, trainer report

Status: Accepted (contract; plugin-engineer slice N0, 2026-11-20, from the
approved plan `planning/plans/ai.tone_match_neural.md`, architect sign-off
2026-11-20).

Builds on: ADR-0011 §3.3/§3.5/§4.2/§5, ADR-0046 (exit codes), ADR-0066
(`sonora-analyze`), ADR-0069 (card-json), ADR-0111 (`.nam` reader, kernels),
ADR-0152 (class E), ADR-0309 (native-chain Tone Match, baseline), ADR-0321
(training block, NC weights). Method: ADR-0324. Research:
`brain/research/2026-11-20-neural-tone-match.md`.

## Summary

A fitted Tone Match model is a `.nam` file (the 0.5.x/0.6.x WaveNet/LSTM
subset our reader accepts; no new format) stored **in the session** at
`<session>/assets/tonematch/<sha256>.nam`, content-addressed, with a sidecar
`<sha256>.card.json` (ADR-0069 fields + ADR-0321 `training` + a new
`tonematch` block) and an optional eco variant beside it. The plugin state
stores only the sha256 and that relative path, plus ten ordinary automatable
parameters. `sonora-analyze tonematch-neural` writes the asset and a report;
it relays the trainer's one-line JSON progress. No protocol change (107 stays
held), no new file format, no RT path change in this ADR.

## Context

The owner wants the guitar Tone Match to be a final product built on a
neural model (plan §0). The kernels, the `.nam` reader and the class E table
exist; what was missing is where the fitted model lives, how the plugin
refers to it, what its card records and how the fit talks to the window.

## Decision

### 1. Model file

- `.nam` JSON, architectures `wavenet_feather` (default) and `lstm` (eco).
  "Standard" and stacked models are never produced (they miss class E).
  `sonora::tonematch::Architecture`.
- A newer NAM architecture is an amendment adding a reader, gated by class E.

### 2. Session storage

- `assets/tonematch/<sha256>.nam` and `assets/tonematch/<sha256>.card.json`,
  relative to the session directory (`model_relative_path`,
  `card_relative_path`). Same sha is never rewritten.
- `validate_asset` refuses any path that is not exactly the content address:
  a hostile state cannot point outside `assets/tonematch`.
- Save / Save As / backup copy the directory like audio files through the
  session's existing asset copy path (slice N2b); a missing asset at load
  leaves the plugin bypassed with a held message; recording is unaffected.
- The stored file is the truth; it is never re-trained on load.

### 3. Plugin state (`sonora/tonematch/plugin_state.h`)

- JSON `{"version":1, "model":{sha256, path, architecture[, eco_sha256,
  eco_path]}, "params":{...}}`. `model` absent = no fit yet.
- Parameters, stable ids, appended never renamed: `input_db` (-24..24, 0),
  `gate_threshold_db` (-96..0, -96 = off), `model_variant` (0 auto, 1
  feather, 2 eco), `cab_ir` (0/1, default off: the reference is miked),
  `eq_low_db`, `eq_low_mid_db`, `eq_high_mid_db`, `eq_high_db` (-12..12, 0),
  `output_db` (-24..12, 0), `mix` (0..1, 1).
- Refused, never clamped: out of range, non-finite, non-integer stepped
  values, unknown keys, newer version, invalid asset. A refused state yields
  the defaults, never half a state.
- Parsing, validation, kernel build and the class E benchmark happen on the
  message/loader thread; the audio thread only reads an atomically swapped
  pointer (plan §3.3, slice N2a).

### 4. Card `tonematch` block (`sonora/tonematch/card_tonematch.h`)

Extends the ADR-0321 `training` block on the sidecar card: `mode`
(capture|isolated|mix), `reference_sha256` (never the file name, never the
audio), `di_take_id`, `region` {start_s, end_s} (5-30 s), `base_model_id`,
`separator_id` + `separator_licence` (mix only), `baseline_score`, `scores`,
`tier` (exact|matched|approximate|not_reached), `eco_variant_sha256`,
`licence_label` (distributable|personal_non_commercial). Policy: the tier is
within the mode's ceiling (capture -> exact, isolated -> matched, mix ->
approximate); an NC separator licence forces `personal_non_commercial`, and
the NC label propagates to the session (ADR-0321 `check_shippable`).

### 5. Trainer command and progress

- `sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav
  [--dry dry.wav] [--mode auto|capture|isolated|mix] [--budget fast|best]
  [--good-enough on|off] --session DIR [--out report.json]`. Exit codes as
  ADR-0046; SIGTERM cancels and keeps the best model only if it beats the
  baseline. Until N1c lands the subcommand is a stub: exit 1,
  "tonematch-neural: not implemented".
- The trainer (`tools/train.sh tonematch`, slice N1a) prints one JSON object
  per stdout line, schema `sonora.tonematch.progress/1`: `phase`
  (baseline|warm_start|fitting|verifying), `step`, `total_steps`, `loss`
  (absent in baseline), `eta_s`, `scores`, `beats_baseline`.
  `sonora-analyze` relays the same lines. `sonora/analyze/tonematch_neural.h`.

### 6. Report

`{"schema":1, mode, tier, kept (neural|chain), stop
(done|good_enough|cancelled|budget), baseline_score, [neural_score, model],
features:[{name, unit, residual, gate, passed, reason}]}`. A missed feature
carries its reason verbatim for the window. Kept `neural` requires a model
that scores no worse than the baseline (never worse than the chain).

### 7. Fakes

`sonora/tonematch/fakes.h` (asset, state, card block per mode) and
`sonora/analyze/tonematch_neural_fakes.h` (trainer lines, report), for
slices N1-N3 to build against. No weights, no audio.

## Rationale

Reusing `.nam` keeps the reader, class E table and parity tests; a new format
would cost a reader, validator and migration for nothing. Content addressing
makes save/backup idempotent and path escapes impossible. A stub subcommand
fixes the dispatch table now, as ADR-0309 and ADR-0315 did.

## Consequences

- N2b adds `assets/tonematch/` to the session's asset copy and load check.
- N1a's trainer must emit exactly the progress schema; N3 parses it with
  `parse_progress_line`.
- Tests: `native_tonematch_contract`, `analyze_tonematch_neural_contract`,
  `analyze_cli_tonematch_neural_stub`.

## Alternatives rejected

- A new "A2" model file: see Rationale.
- Storing the model in the user library only: the session would not travel.
- Storing the reference audio or name for re-fitting: ADR-0011 §5; the
  stored model is the truth.
- A protocol query for progress: the child's stdout is enough (as ui/beat).
