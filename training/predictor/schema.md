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
