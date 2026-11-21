# ADR-0339: Reference FX report `sonora.refx/1`, pipeline seams and privacy

- Status: Accepted (contract, C1). Analysis and apply land in PR-1, the ssp
  tool in PR-2, the inverse estimator (ADR-0340) in PR-3.
- Date: 2026-11-21
- Plan: `planning/plans/ai.reference_fx_analysis.md`
- Composes with: ADR-0011 §4.1/§4.6/§5, ADR-0309 (CMA-ES search, render
  method b), ADR-0315/0318 (report style, strict JSON), ADR-0321 (model
  lifecycle), ADR-0324 (grade vocabulary), ADR-0328 (separation backend),
  ADR-0330 (presets).

## Summary

- `sonora-analyze reference-fx` (PR-1) separates a reference mix, measures
  each stem's reverb, delay, modulation, width, dynamics, saturation, EQ and
  density, and searches settings of OUR processors that come closest. The
  result is the report `sonora.refx/1`; applying it is ordinary, visible,
  undoable session operations (ADR-0011 §4.1). Nothing hidden.
- No protocol change and no session-format change.

## 1. Where the contract lives

`plugins/analyze/include/sonora/analyze/refx_report.h` (types),
`refx_report_json.h` (strict JSON, privacy gate), `refx_pipeline.h` (seams,
composition), `refx_fakes.h`; schema `docs/schemas/refx-1.schema.json`. The
plan named `common/analysis/`; that module does not exist and every
neighbour contract (tonematch, mixbalance, master) lives in
`plugins/analyze`, so this one does too. Header-only, standard C++17.

## 2. Report

`format`, `reference {sha256, duration_s, sample_rate, tempo_bpm}`,
`separation {model, non_commercial, stems[{name, leak_db<=0, confidence 0..1}]}`,
`stems[{role, effects[{kind, params[{id,value}], grade, reason, method}]}]`,
`chain[{role, plugin_id, params}]`, `search {distance, iterations, time_s, seed}`,
`unreached[]`. Roles: drums kick snare toms cymbals bass vocal guitar keys
other. Grades: ADR-0324's `exact|matched|approximate|not_reached`, but an
effect estimated from a mix is **never `exact`**: the parser refuses it.
Method: `dsp|net|search`. Parsing is strict (unknown/missing keys,
non-finite numbers, unknown enums refused), as ADR-0309/0315.

## 3. Seams

`ReferenceFxAnalyzer` composes injected stages: `SeparationBackend`
(ADR-0328, reused as is), `RefxDescriptor` per effect kind (classical),
`RefxEstimator` (ADR-0340 warm start; may be null or unavailable, then the
run stays classical), `RefxChainRenderer` (stereo, latency compensated) and
`RefxSearcher` (CMA-ES, bounded by `ai.mix_space` hard limits). Budget per
stem: 60 s, 400 renders, 10 s excerpt, fixed seed; same reference and seed
give the same report. Cancel through `RunOptions::cancel`. Offline only:
none of it is reachable from a `process`.

## Privacy

Binding. Reference audio and stems stay in the cache directory (mode 0700);
never sent to Claude, never in a preset, never in logs. The report names
the reference by sha256 only. What leaves for the local agent goes through
`build_refx_agent_payload`, which refuses any key named `path`, `file`,
`filename`, `file_name`, `audio`, `samples`, `pcm` or `url` at any depth;
the schema has no such property (contract test).

## Consequences

- PR-1 implements descriptors, searcher and command against these seams;
  the fakes keep the UI and planner testable without them.
- A field added later is a `sonora.refx/2` or an amendment here, never a
  side edit.

## Amendment 1 (PR-1, 2026-11-21): leakage, distance, privacy gate

Additive; no change to `sonora.refx/1`'s keys.

- **Leakage.** `ReferenceFxAnalyzer` takes an optional `RefxLeakEstimator`
  (last constructor argument). It returns, per separated stem, `leak_db`
  (<= 0) and `confidence` (0..1), which fill `separation.stems[]` and the
  `RefxStemAudio` the descriptors see. Without it the report keeps the old
  placeholders. The shipped `RefxEnvelopeLeakEstimator` reads the stems'
  20 ms power envelopes (floor under the stem's own gaps, else the share that
  follows another stem's envelope); it is a proxy, validated on synthetic
  bleed only, and confidence maps -6 dB to 0 and -30 dB to 1. The plan's
  caps apply in the descriptors: leakage worse than -12 dB never grades above
  Approximate (descriptors never grade above it anyway; only the search may
  grade Matched) and worse than -6 dB is Not reached for reverb, delay and
  modulation.
- **`search.distance`** is the mean of the searched stems' final distances,
  not their sum, so a mix with more stems does not read as a worse match.
  `iterations` and `time_s` remain sums.
- **Privacy gate.** Key tokens are matched case-insensitively after
  splitting at non-alphanumerics and camel-case boundaries, so `FilePath`,
  `sourceURL` and `Audio_Data` are refused while `profile` and
  `sample_rate` are not; `uri` and `directory` join the list. A string value
  is refused when a word in it is an absolute path (`/a/b`, `~/`, a drive
  letter, UNC) or has a scheme (`://`). `write_refx_report` now validates
  like the parser (an Exact stem, a bad sha256, a leak above 0 dB) and runs
  the same gate, so a producer cannot emit what a consumer refuses.
