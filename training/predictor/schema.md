# Tone parameter predictor: shared schema (ADR-0310)

The C++ side (`plugins/analyze/include/sonora/analyze/param_predictor.h`) is
the definition; the trainer mirrors it.

## Input: feature vector

`feature_vector(FeatureSet)`: families in the set's order (the profile's
`families`, registry layout), values in spec order. Each value contributes
its numbers, then one validity flag (1 valid, 0 invalid). An invalid or
non-finite number is written 0. The feature registry's schema version is the
input schema version: a registry change retrains every head.

## Output: parameters

One entry per `InstrumentProfile::params` row, in order, normalised to
[0, 1] by `normalise_param` (linear, or geometric when `log`; stepped
choices are rounded on the way back by `denormalise`). The model also emits
log-sigma per parameter; `exp(log_sigma)` becomes `WarmStart::step_scale`
and must lie in (0, 1], else the prediction is refused.

## Report line

`warm_start: model <model_id>` when the prediction was used;
`warm_start: none (<reason>)` otherwise. Reasons: `off`, `no model`,
`no head for this instrument`, the predictor's error (e.g. `missing model`),
`invalid prediction: <why>`. The JSON field is
`warm_start {model_id|null, reason, evaluations_saved_estimate: null}`
(written by PR-B with the CLI flag).

With `--warm-start off` the search request carries no warm start and the
result is bit-identical to the search without a predictor.

## Runtime (`param_mlp_v1`, slice P4)

- The manifest entry has `input.layout: "param_mlp_v1"`, a size under 1.5 MB
  (1 500 000 bytes) and the digest of the file; `auto` looks for the entry
  named `param_predictor_<head>` (`guitar`, `drums`, `vocal`), and
  `--warm-start <name>` names one. A model that is `conditional` or
  `non_commercial` is refused (cleared weights only) and the line says so.
- One input `[1, N]` float32: `feature_vector` as is. The graph carries its
  own input normalisation (the trainer exports it inside the ONNX), so the
  runtime sends the raw vector and the two sides cannot drift.
- One output `[1, 2P]` float32, `P = InstrumentProfile::params.size()`: P
  normalised parameters, then P log-sigmas. Any other size, or a non-finite
  value, is refused.
- The predictor times one query (after one untimed warm-up run, one thread):
  over 20 ms the head is not used (`warm_start: none (too slow (X ms, limit
  20.0 ms))`). The figure goes in the report as `query_ms`.
- The prediction is the command's static seed with the searched parameters
  replaced; steps and parameter ids must match the static seed
  (`warm_start_valid`'s `static_seed` argument), values inside each row's
  range. Every refusal is a reason in the report; the search then runs as
  without the hook.
- Report JSON: `"warm_start": {"model_id", "reason", "query_ms",
  "evaluations_saved_estimate": null}`, optional in a tonematch report;
  the console prints the `warm_start: ...` line.
- Tests build their own graph bytes (`tests/tiny_onnx.h`); no trained weight
  and no dataset is committed.
