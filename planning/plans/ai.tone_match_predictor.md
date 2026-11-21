# Plan: ai.tone_match_predictor - chain-parameter predictor as a warm start of the tone search

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-21
Every section is filled or says `N/A - <reason>`.

Sources: `ai.tone_match_plugin.md` (ADR-0309, §3 and the follow-up line),
`ai.neural_models.md` §2 row 2 and group G3, `ai.tone_match_neural.md` order
item 6. ADR-0310 was reserved for this item; it is written by slice P1.

## 1. Goal and user experience  (architect)

The user runs Tone Match (guitar), Drum Tone Match or Vocal Glue exactly as
today. Nothing new on screen except a faster progress bar: before the search
starts, a small model reads the reference features and proposes the chain
parameters; the search (CMA-ES, ADR-0309) starts from that proposal instead
of the static seed. The result is still the search's result, judged by the
same residuals and verdicts. The report gains one line: `warm_start: model
<id> | none` and the evaluation count.

Rules that bind every slice:
- **Warm start only.** The predictor never replaces the search and never
  emits a final proposal. A missing, corrupt or slower model falls back to the
  static seed silently in the result and loudly in the report (`warm_start:
  none, reason`). The search outcome can never be worse than with the seed
  alone beyond the noise of the seed (acceptance below).
- **Offline, never RT.** Runs inside `sonora-analyze`; nothing reaches
  `Session::process()`.
- **Heads.** One trainer, one contract, heads chosen by instrument profile:
  `drums` (snare/kick), `vocal`, `guitar`. Default decision: build **drums
  first, then vocal; guitar last and only if** the neural fit
  (`ai.tone_match_neural`, ADR-0323/0324) leaves the classic chain search in
  use for guitar and the gate below is met there too. The neural fit supersedes
  the guitar head's purpose.
- **Ship gate.** A head ships only if it saves at least **30% of the search's
  evaluations** (§7, measured). Below that it is not installed and the search
  alone stays.

Out of scope: replacing CMA-ES; a tone-embedding model (later item); any RT
inference; GPU training; committing non-commercial weights or datasets.

Acceptance: `sonora-analyze tonematch|drumtone|vocalglue ... --warm-start
auto|off` produces the same report schema plus `warm_start`; with `off` the
result is bit-identical to today's.

## 2. Design  (visual-designer)

N/A - no new screen; the existing windows show the extra report line as text
(one string from the report, no layout change).

## 3. Contracts and integrations  (architect + owner engineer)

Decisions (defaults taken, recorded in ADR-0310):

1. **Seam: features -> parameters.** New header
   `plugins/analyze/include/sonora/analyze/param_predictor.h`:
   - `enum class PredictorHead { Guitar, Drums, Vocal }`, chosen from the
     request's `InstrumentProfile` (a fixed mapping function
     `head_for(profile)`; unknown profile -> no warm start).
   - `struct PredictorInput { PredictorHead head; FeatureSet reference; }`
     (the same `FeatureSet` the search already computes; no new feature
     extraction, so the feature schema version is the input schema).
   - `struct WarmStart { ChainProposal seed; std::vector<double> step_scale;
     std::string model_id; }` - `step_scale` per parameter in normalised
     [0,1] units, the model's confidence, used as CMA-ES initial sigma; empty
     = searcher default.
   - `class ParamPredictor { virtual bool predict(const PredictorInput&,
     WarmStart& out, std::string& error) = 0; }`.
2. **Hook on the search: optional field, no new virtual.**
   `SearchRequest` gains `std::optional<WarmStart> warm_start;` (in a new
   small header included by `tone_search.h`, per code-structure rules). The
   searcher, when it is set, uses `warm_start->seed` instead of `seed` and
   `step_scale` as initial sigma. `ToneSearcher::search` signature unchanged,
   so drum and vocal searchers keep compiling. Why: one field is the cheapest
   seam to keep and to remove; a new virtual would touch every searcher.
3. **Fake.** `param_predictor_fakes.h`: `FakeParamPredictor` returns the true
   parameters of the fake renderer (`tone_search_fakes.h`) plus a fixed
   offset, so a contract test proves the hook cuts evaluations against the
   fake renderer with a known answer, and `FailingParamPredictor` proves the
   fallback.
4. **Model format and runtime.** ONNX through ONNX Runtime, already linked
   by `plugins/analyze/CMakeLists.txt`; loaded through the ADR-0066 model
   manifest (layout name `param_mlp_v1`, input = flattened feature vector in
   schema order, output = normalised params + log-sigma). Size < 1.5 MB,
   50-300 k parameters, < 20 ms per query on one core.
5. **Licensing.** Weights trained only on our own/free source clips; a head
   trained on anything non-commercial is marked `non_commercial` in the
   manifest (ADR-0328 §1) and never committed. Datasets are never committed.
6. **CLI.** `--warm-start auto|off` (default `auto`); report field
   `warm_start {model_id|null, reason, evaluations_saved_estimate:null}`.

Batch render API: **not on main** (checked 2026-11-21: no
`render(settings[], clip) -> features[]` in `plugins/analyze/include`; only the
single `ChainRenderer`). Default: slice P2 adds it as a C++ tool
`sonora-analyze render-batch <settings.jsonl> <clip.wav> -> features.jsonl`
over the existing `ChainRenderer` + `FeatureExtractor` (no new contract
header beyond a CLI subcommand, because training is the only caller). It is
not part of P1.

Deliverables / paths: `brain/decisions/ADR-0310-tone-param-predictor-warm-start.md`;
`plugins/analyze/include/sonora/analyze/param_predictor.h`,
`param_predictor_fakes.h`, `warm_start.h`; the `SearchRequest` field; contract
test `analyze_param_predictor_contract`; `training/predictor/schema.md`
(feature-vector order and param normalisation shared with Python).
Reserved numbers: **ADR-0310** (this item, already reserved). No protocol
change, no session-format change. No further ADR needed.
Acceptance: contract test passes in the micro build: with
`FakeParamPredictor` the fake search reaches the same verdict in fewer
evaluations; with `FailingParamPredictor` or `--warm-start off` the result is
identical to the no-hook result.

## 4. DAW core  (rt-engineer)

N/A - offline analyzer only; nothing reachable from `Session::process()`.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

- P2 `render-batch` subcommand (above).
- P4 `OrtParamPredictor` in `plugins/analyze/src/param_predictor_ort.cpp`:
  loads the manifest entry, normalises features, runs ORT single-threaded,
  denormalises; wired into tonematch, drumtone and vocalglue command paths.
CPU class: N/A - offline, not a processor (ADR-0011 applies to RT inserts).
Acceptance: ORT parity test (fixture <= 256 KB) agrees with the PyTorch
export within 1e-4; one query < 20 ms in Release on the CI runner (logged,
not a timing-gated test).

## 6. UI  (ui-engineer)

N/A - the windows already show report text; the `warm_start` line arrives
through the report. A UI toggle is not planned (default `auto`).

## 7. Tests  (tester)

- `analyze_param_predictor_contract` (P1, label `analyze`).
- `analyze_render_batch` (P2): same settings twice -> identical features.
- `training/tests/test_predictor_*.py` (P3): dataset shapes, tiny train run
  on 200 pairs on CPU, export round-trip.
- `analyze_param_predictor_ort_parity` (P4).
- **30% gate (P5, measurement, not CI):** on a held-out set of 50 targets per
  head (synthetic targets with known params, plus 10 real reference regions
  from owner material with consent), run the search with `--warm-start off`
  and `auto`, same rng seeds (3 seeds each); count evaluations until the
  search first reaches the final verdict of the `off` run (or green). Ship
  the head iff median saving >= 30% and no target ends with a worse verdict.
  Script `tools/predictor-gate.sh`, result table pasted into the PR.
No wall-clock assertions anywhere.

## 8. QA  (tester)

Run each shipped head on two real references from the UI window: progress
reaches the same or better verdict, report shows `warm_start: model ...`;
delete the model file -> report shows `warm_start: none (missing model)` and
the search still completes.

## 9. Quality checks

ASan on the analyze tests (nightly); no RT audit needed (offline); file size
under ~500 lines (`tone_search.h` gets only an include and one field);
code-review focus: fallback paths, manifest licence flag, no committed
weights over the ADR-0328 rules. Docs: `docs/` tone-match page gains the
warm-start paragraph (P4).

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`; `.claude/context/` file for plugins/analyze and training.

## 11. Dependencies and order

Grouped by context (CI budget), 3 PRs:
1. **PR-A contract** (P1): ADR-0310, headers, fakes, contract test. Lands first.
2. **PR-B data + trainer + runtime, drums head** (P2+P3+P4+P5 for `drums`):
   one analyze/training feature PR; it ships the head only if P5 passes,
   otherwise it merges the code with the head gated off (no model in the
   manifest) and says so in the title.
3. **PR-C vocal head** (P6): training config + gate run; guitar head (P7)
   only after `ai.tone_match_neural` lands and only if the classic search is
   still the guitar path.

Training slices are **CPU-only** (the host GPU is broken). The MLP is small;
CPU training is assumed minutes to an hour per head - unverified, see §12.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| P1 contract: ADR-0310, param_predictor.h, warm_start.h, fakes, SearchRequest field, contract test, training/predictor/schema.md | plugin-engineer | S | high (contract) | opus | feat/tmp-contract | main | ADR-0310, analyze/include, analyze/tests, training/predictor/schema.md |
| P2 render-batch subcommand | plugin-engineer | M | med | sonnet | feat/tmp-b/render-batch | PR-A | analyze/app, analyze/src/render_batch* |
| P3 trainer: dataset gen over P2, MLP, export ONNX, CPU only | ml-engineer | M | med | sonnet | feat/tmp-b/trainer | PR-A | training/predictor/*, training/configs/predictor_*.yaml, training/tests |
| P4 OrtParamPredictor + CLI flag + report field + parity test + docs | plugin-engineer | M | med | sonnet | feat/tmp-b/ort | PR-A | analyze/src/param_predictor_ort*, analyze/tests, docs |
| P5 drums head training + 30% gate | ml-engineer | M | med | sonnet | feat/tmp-b/drums-gate | P2+P3+P4 | training/configs, tools/predictor-gate.sh |
| P6 vocal head + gate | ml-engineer | S | med | sonnet | feat/tmp-c-vocal | PR-B merged | training/configs |
| P7 guitar head (conditional, last) | ml-engineer | S | med | sonnet | feat/tmp-d-guitar | PR-C + ai.tone_match_neural | training/configs |

Integrator: plugin-engineer of P4 for PR-B.
Single PR titles: "contracts: tone param predictor warm start (ADR-0310)";
"ai.tone_match_predictor: trainer, ORT runtime, drums head"; "ai.tone_match_predictor: vocal head".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Hook shape: new virtual vs optional request field | Optional `warm_start` field in `SearchRequest`; signature unchanged |
| Which heads | Drums, then vocal; guitar last and conditional on the neural fit leaving the classic search in use |
| Batch render API on main? | No; P2 adds `render-batch` as a CLI over existing interfaces |
| GPU | None; CPU-only training. Unverified: CPU time per head. Researcher measures one epoch of a 300 k MLP on 50 k pairs on the owner's host before P5 sizes its dataset |
| Data size 50-200 k pairs renders cost | Unverified: render throughput of P2 per core; researcher measures pairs/s; default 50 k pairs if under 100/s |
| Weights/datasets licence | Own/free clips only; non-commercial marked in manifest, never committed (ADR-0328) |
| 30% measured how | §7 gate: median evaluations to the `off` verdict, 3 seeds, 50+10 targets per head |
| Query latency < 20 ms | Assumed; P4 logs it; over budget -> head not shipped |
| Where it lives | `plugins/analyze` (C++) and `training/predictor` (Python), like the neighbours |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
