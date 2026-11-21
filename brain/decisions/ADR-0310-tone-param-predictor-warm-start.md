# ADR-0310: Tone parameter predictor as a warm start of the tone search

- Status: Accepted (contract, P1). Render-batch, trainer, ORT runtime and the
  drums head land in PR-B; vocal head in PR-C; guitar head conditional.
- Date: 2026-11-21
- Plan: `planning/plans/ai.tone_match_predictor.md`
- Composes with: ADR-0309 (CMA-ES search, seams), ADR-0311 (drum profiles),
  ADR-0312 (vocal glue), ADR-0066 (model manifest), ADR-0328 (weights licence).

## Summary

- A small model reads the reference `FeatureSet` and proposes a starting
  chain; the search still runs and decides. Warm start only, never a final
  proposal, offline only (`sonora-analyze`), never on the audio thread.
- Seam: `param_predictor.h` (`PredictorHead`, `head_for`, `PredictorInput`,
  `ParamPredictor::predict`, `resolve_warm_start`, `warm_start_line`) and
  `warm_start.h` (`WarmStart`). `SearchRequest` gains one optional field
  `warm_start`; `ToneSearcher::search` is unchanged.
- Unset `warm_start` is exactly today's search. `--warm-start off`, no head,
  no model, a failed or an invalid prediction all leave it unset; the report
  says `warm_start: none (<reason>)`, else `warm_start: model <id>`.
- No protocol change, no session-format change.

## 1. Heads

`PredictorHead {Guitar, Drums, Vocal}`. `head_for(profile)`: Guitar -> Guitar,
Kick/Snare -> Drums; a class without a head gives no warm start, never a
borrowed head. Vocal Glue has no `InstrumentProfile`; its command names
`Vocal` itself. Build order: drums, vocal, guitar last and only if the
neural fit (ADR-0323/0324) leaves the chain search in use for guitar.

## 2. Hook

`std::optional<WarmStart> SearchRequest::warm_start`, in its own header so
`tone_search.h` gains one include and one field. When set, a searcher starts
from `warm_start->seed` and uses `step_scale` (per `InstrumentProfile::params`
entry, normalised [0,1], empty = default) as its initial sigma. A searcher
that ignores the field behaves as before, so drum and vocal searchers keep
compiling untouched. Why: one field is the cheapest seam to add and remove; a
new virtual would touch every searcher.

## 3. Validation and fallback

A prediction is trusted only if it carries a model id, its chain passes
`proposal_valid` against the profile's template, every parameter is finite
and every step scale is in (0, 1] with one entry per profile parameter.
Anything else is dropped, not clamped, and reported as the reason.

## 4. Model, CLI, licence

ONNX through ONNX Runtime, loaded via the ADR-0066 manifest (layout
`param_mlp_v1`: input = `feature_vector` in schema order, output =
normalised params + log-sigma), < 1.5 MB, < 20 ms per query. CLI
`--warm-start auto|off` (default auto). Weights only from our own or free
clips; non-commercial heads are marked in the manifest and never committed;
datasets are never committed. The shared input/output layout is
`training/predictor/schema.md`.

## 5. Ship gate

A head ships only if it saves at least 30% of the search's evaluations
(median, held-out set, plan §7) and no target ends with a worse verdict.

## Consequences

The real CMA-ES searcher honours the field in PR-B (P4); until then the field
is set by nobody but tests, and every command's output is unchanged.
