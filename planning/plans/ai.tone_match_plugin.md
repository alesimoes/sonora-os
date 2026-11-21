# Plan: ai.tone_match_plugin - Tone Match: reach a reference guitar tone, distortion included, with visible native-plugin settings

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Research: `brain/research/2026-11-20-guitar-tone-matching.md`.
Binds: ADR-0011 §3.3/§3.4/§4.1/§5, ADR-0004, ADR-0066, ADR-0069, ADR-0072,
ADR-0111, ADR-0165, ADR-0061. Distinct from `claude.assistant` (mix advice).

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(tonematch)` / `analyze.run(tonematch)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. On main today

- `sonora-analyze tone` (ADR-0072): 31 third-octave bands, crest, HF
  flatness, capture suggestion + residual EQ, "no captures installed".
- Amp processor = capture player only (Input, Output, Mix, Normalise); no
  amp knobs. Parametric natives usable for a search: `eq`, `saturator`
  (Drive/Shape/Mode/Focus/Tone/Mix/Output), `amp` Input, `cab` IR.
- Zero captures installed (`ampcab.captures`, `ampcab.budget` doing).
- `StemSeparator` with HPSS baseline (ADR-0165); ML backend todo.
- UI pattern for running an analyzer pass: `ui/beat` spawns `sonora-analyze`
  through `platform::ChildProcess` and reads its JSON.

## 1. Goal and user experience  (architect)

Flow (Tone Match window, opened from a guitar track's insert menu):
1. Drag a reference file onto the window. Waveform shows; the operator
   marks a **region of 5-30 s where the guitar is exposed** (default: required;
   the window suggests the loudest harmonic-dominant 20 s, operator confirms).
2. Isolation toggle "Guitar in a mix": default **on = HPSS harmonic stem
   (local, on main, no network)**; when `logic.stem_split.rest` lands, the
   ML "Other" stem replaces it automatically if installed (backend: `ai.neural_models`
   G2, htdemucs / Open-Unmix via ONNX Runtime; NC weights allowed for the
   owner's personal use, 2026-11-20; the report and window show the NC label).
   Never a network call.
3. "Play 20 s": the operator plays (DI is recorded to a temp take on the
   track's input, the normal record path; it is a real take, kept).
4. "Match": `sonora-analyze tonematch` runs offline; a progress bar and a
   per-feature meter (Spectrum, Distortion, Dynamics, Fizz, Cab) converge,
   each green/amber/red against its tolerance (§ metric).
5. Result: a proposed chain of native inserts with visible values
   (pre-EQ -> Saturator -> Amp[capture, Input] -> Cab[IR] -> post-EQ). A/B
   button switches reference region / your DI through the proposed chain,
   loudness matched. "Apply" writes ordinary insert/parameter operations as
   **one undo step**; every knob stays editable. Nothing hidden: no extra
   processor exists that is not a normal plugin on the strip.

What "the same tone" means (honest promise, shown in the window's help):
the **guitar chain's** spectrum, distortion character and dynamics measured
on the reference region come within the tolerances below. It does **not**
reproduce the mix bus, room, mic choice blended with the room, the guitar,
the strings or the hands; those stay in the residual and the window says
"residual beyond reach of the chain" per feature when red.

Metric (all on loudness-normalised, 48 kHz mono sums, region only):
| Feature | Measure | Tolerance (green) |
|---|---|---|
| Fine spectrum / cab | 1/12-octave long-term spectrum 80 Hz-8 kHz, mean removed, RMS diff | <= 1.5 dB |
| Timbre texture | MFCC 1-13 mean and std, Euclidean | <= 2.0 (units of ADR-0309 table) |
| Distortion harmonics | H2..H7 levels rel. H1 on detected sustained notes, odd/even ratio | each <= 3 dB; odd/even <= 2 dB |
| Distortion vs level | harmonic ratio slope between soft and loud notes (10 dB apart) | <= 2 dB/10 dB |
| Dynamics / sag | onset-to-sustain ratio, envelope crest, 10-90 % decay time | crest <= 1.5 dB; decay <= 20 % |
| Fizz / noise | flatness >= 5 kHz, level 5-12 kHz rel. total | <= 0.05; <= 2 dB |
Out of the metric: absolute level, stereo, reverb tail longer than 300 ms
(reverb is a separate insert the operator adds), anything below 80 Hz.
Owner's ear: ABX in `planning/FINAL-ACCEPTANCE.md` (§8).

Out of scope: naming or identifying any artist, band, song or product;
training a NAM from a reference (see §12, method d); any cloud call;
real-time continuous re-matching while playing.

Acceptance: synthetic suite of §7 passes; Apply produces one undo step whose
undo restores the strip bit-exactly.

## Method (decision recorded in ADR-0309)

| Method | Cost | Risk | Reaches distortion? |
|---|---|---|---|
| (a) capture selection + EQ (ADR-0072) | done | low | only by choice among captures; none installed |
| (b) **search over native chain params** against the fine metric (CMA-ES, gradient-free, on our own C++ processors offline) | M-L | med | yes for saturator-class drive, onset compression, fizz; limited by the chain's expressiveness |
| (c) neural predictor (reference features -> chain params), trained on renders of our own chain | L + data | med-high | same ceiling as (b), faster; needs (b)'s render engine to make training data |
| (d) new NAM capture from the reference | - | infeasible | NAM needs the device's paired input/output; a mix has output only, no DI of the same device, plus mix/room/guitar baked in; a capture from it would also be a capture of someone else's record, not of hardware we own (ADR-0011 §3.3) |

**Recommended: (a) as seed, then (b).** (a) picks the starting capture (or
"no captures installed" -> saturator-only chain); (b) refines with
CMA-ES (pop 12, <= 400 evaluations, deterministic seed) rendering the
operator's own DI through the real native processors offline. Using the
real DI is the key: our side of the comparison is exact, so only the
reference side is estimated. (c) is deferred to a follow-up item
`ai.tone_match_predictor`, warm start only, never replacing (b) (ADR-0066:
classical path default).

What params can and cannot do (b vs neural): pre/post EQ and IR choice
fit spectrum and cab to tolerance; saturator Drive/Shape/Mode + amp Input
fit harmonic ratios and their level slope within the family of static
waveshapers plus one capture; Focus/Tone fit fizz. Not reachable by params:
a distortion whose character differs from every installed capture
(e.g. power-amp sag of a specific amp, multi-stage cascaded clipping with
inter-stage filtering). That needs a NAM-class capture of that hardware,
which only `ampcab.captures` can add. The result then says "Distortion:
residual X dB (no installed capture is close; closest: <capture_id>)".

## 2. Design  (visual-designer)

Tone Match window spec: reference strip with region handles, isolation
toggle, five feature meters with tolerance bands, proposed chain as a row of
mini faceplates, A/B, Apply/Cancel. Original drawing, no brand words.
Deliverables: `docs/design/tone-match.md` (no committed screenshots).
Acceptance: spec covers every state: empty, no region, analysing,
converged, partial (amber/red), no captures installed, cancelled, error.

## 3. Contracts and integrations  (architect + plugin-engineer)

PR 1 (contract, its own small PR): ADR-0309 + headers in
`plugins/analyze/include/sonora/analyze/`:
- `tone_features.h`: `ToneFeatures` (fine_db[ ] 1/12-oct, mfcc mean/std[13],
  harmonics[6], odd_even_db, harmonic_slope, crest_db, onset_sustain_db,
  decay_ms, fizz_flatness, fizz_db, per-field validity), strict JSON
  parse/write, `ToneTolerances` with the table of §1.
- `chain_proposal.h`: `ChainProposal` = ordered list of
  `{plugin_id, params[{id, value}], capture_id?, ir_id?}` restricted to
  `eq|saturator|amp|cab`; `per_feature_residual`, `verdict` per feature.
- `tone_search.h`: `ChainRenderer` interface (render DI through a proposal,
  offline) and `ToneSearcher` interface; `tone_search_fakes.h` (fake
  renderer = known linear filter + tanh, fake searcher).
- Subcommand slot `tonematch` + `cmd_tonematch_stub.cpp`; CLI
  `sonora-analyze tonematch <ref.wav> --region S:E --di di.wav
  [--isolate none|hpss|ml] [--out r.json]`; report shape and exit codes as
  ADR-0072 §8 / ADR-0046.
- Contract test `analyze_tonematch_contract`.
Reserved numbers: **ADR-0309** (features, metric, search, report);
**ADR-0310** reserved for the predictor follow-up only. **No protocol
change**: the UI spawns the analyzer like `ui/beat`, and Apply uses existing
insert/parameter operations. Protocol stays 104 (105 autosave, 106 assistant).
No session-format change.
Acceptance: contract test passes in the micro build; ADR numbers checked
by `tools/pre-pr.sh`.

## 4. DAW core  (rt-engineer)

N/A for new engine work: DI capture is the normal record path; Apply uses
existing insert/param operations grouped in one undo transaction (existing
grouping API). No change reachable from `Session::process()`.

## 5. Plugins, DSP, host  (dsp-engineer)

- S2 `features`: `plugins/analyze/src/tone_features*.cpp` - 1/12-oct
  spectrum (reuse `TimbreMeasurer` FFT front end), MFCC, sustained-note
  detection (pitch via existing tuner YIN in `common/dsp`), harmonic levels,
  envelope stats, fizz. Offline, allocates freely.
- S3 `renderer`: `ChainRenderer` that instantiates the real native
  processors (`eq`, `saturator`, `amp`, `cab`) offline via the plugin SDK,
  same code as the RT path, block 256. With no captures: amp slot omitted.
- S4 `search`: CMA-ES (own ~200-line implementation, no new dependency),
  normalised param space, seed from ADR-0072 suggestion, cost = weighted sum
  of feature residuals / tolerances, cancel via ProgressSink; budget
  <= 60 s for a 20 s region (target, measured in §9).
- S5 `isolation`: region extraction + HPSS harmonic via `StemSeparator`;
  `ml` uses the backend when installed else exits 1 "ml stem model not
  installed" (never silent fallback, ADR-0066).
- RT: none of this runs in a plugin's `process`. The applied plugins are
  existing processors with their CPU classes unchanged.

## 6. UI  (ui-engineer)

S6: `ui/tone_match/` (new module, like `ui/beat`): window per §2, temp DI
recording via existing record API, spawn `sonora-analyze tonematch`,
parse `ChainProposal`, A/B through the proposed chain on a preview strip,
Apply = one undo group. File name of the reference echoed verbatim only.

## 7. Tests  (tester)

Synthetic, no hardware, no ear (label `analyze`, `dsp_`/`native_` naming
where reachable from `sonora_portable`):
- Generator: free synthetic "guitar" DI (Karplus-Strong plucks, chords and
  single notes at two dynamics 10 dB apart, seeded). Target = DI through the
  native chain with **known** params. Search must reach every feature green
  and recover params within 0.1 normalised (or metric-equivalent).
- One test per feature, isolated: vary only (i) post-EQ -> fine spectrum,
  (ii) IR -> cab/cepstrum, (iii) saturator Drive -> harmonic levels and slope,
  (iv) Shape/Mode (asymmetric) -> odd/even, (v) amp Input / compressor-like
  onset -> dynamics, (vi) Tone/Focus -> fizz. Each asserts the feature moves
  monotonically with its param and the search recovers it while the others
  stay within tolerance.
- Mix robustness: target + seeded synthetic drums/bass at -6 dB, isolate
  hpss; feature error stays within 1.5x tolerance.
- Metric regression: golden `ToneFeatures` JSON for 4 fixed signals.
- Honest failure: target made with a waveshaper outside the chain family
  -> verdict red on Distortion, report non-empty residual, exit 0.
- No captures: chain without amp slot, message "no captures installed",
  still matches saturator-class targets.
- Budget: search on 20 s region timed, `timing` label, RUN_SERIAL.
Suite under 60 s with `SONORA_DSP_QUICK=1` (fewer evaluations).

## 8. QA  (tester)

CLI scenarios on synthetic files; UI states of §2 via unit tests on the view
model (running the real UI is not part of this plan). Owner's ear goes in
`planning/FINAL-ACCEPTANCE.md`: ABX on 10 synthetic targets plus 3
references of the owner's choice; pass = owner prefers or cannot tell in
>= 7/10 synthetic; real references judged qualitatively, residual verdicts
recorded.

## 9. Quality checks

ASan on analyze tests (nightly); RT audit only on the confirm that Apply
adds no RT code; search time and peak memory measured and in the PR;
files < 500 lines (features split per family); code-review focus: no name
lists, no network, strict parsers. Docs: `docs/user/tone-match.md`.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md` (no brand), ADR-0066 (no
silent model fallback).

## 11. Dependencies and order

PRs grouped by context (CI budget): 3 PRs.
1. **PR-A contract** (S1): ADR-0309 + headers + fakes + stub + contract test.
2. **PR-B analyze feature = MVP** (S2+S3+S4+S5+S7 integrated): CLI
   `tonematch` end to end, saturator-only chain works with zero captures.
   The owner can hear it the same day: the report's proposal is applied by
   hand or via S6. First deliverable.
3. **PR-C UI** (S2-design + S6 + docs): Tone Match window. Starts from PR-A
   with the fake searcher in parallel with PR-B; lands after PR-B.
Follow-ups (own items): `ai.tone_match_predictor` (method c, ADR-0310),
real-capture tuning once `ampcab.captures` lands.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract | plugin-engineer | M | high | opus | feat/tonematch-contract | main | analyze/include, app stub, test, ADR-0309 |
| S2 features | dsp-engineer | L | med | sonnet | feat/tonematch-b/features | PR-A | analyze/src/tone_features* |
| S3 renderer | plugin-engineer | M | med | sonnet | feat/tonematch-b/render | PR-A | analyze/src/chain_renderer* |
| S4 search | dsp-engineer | M | med | sonnet | feat/tonematch-b/search | PR-A | analyze/src/tone_search*, cmd_tonematch.cpp |
| S5 isolation | dsp-engineer | S | med | sonnet | feat/tonematch-b/isolate | PR-A | analyze/src/tone_isolate* |
| S7 tests | tester | M | med | sonnet | feat/tonematch-b/tests | PR-A | analyze/tests/test_tonematch_* |
| D design | visual-designer | S | low | haiku | feat/tonematch-ui/design | main | docs/design/tone-match.md |
| S6 UI | ui-engineer | L | med | sonnet | feat/tonematch-ui/window | PR-A | ui/tone_match/** |

Integrator: plugin-engineer (PR-B), ui-engineer (PR-C).
Single PR titles: "analyze: tonematch - match a reference guitar tone with
native chain parameters (ADR-0309)"; "ui: Tone Match window (ai.tone_match_plugin)".

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Guitar mixed with band | require a region where guitar is exposed + HPSS harmonic; ML stem when installed |
| No captures installed | saturator-only chain; distortion verdict honest; message "no captures installed" |
| Which params the search may touch | pre/post EQ (4 bands each), saturator Drive/Shape/Mode/Focus/Tone, amp Input, IR choice; never Output beyond loudness match |
| Search time too long | cap 400 evals; QUICK mode 60; report "stopped at budget" |
| Metric does not match the ear | tolerances in ADR-0309 are starting values, tuned from FINAL-ACCEPTANCE results |
| Reference name | echoed verbatim, never parsed or stored beyond the report |
| Models (later ML stem, predictor) | manifest with sha256, licence and provenance (ADR-0066); never downloaded. NC weights: per-machine asset, never in git or a public image (`ai.neural_models` §1.2) |
| Real-time continuous matching | out of scope |
| DI kept? | yes, it is a normal take on the track |

## 13. Done =
- [ ] contract PR merged
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios of section 8 done; owner ABX line added to FINAL-ACCEPTANCE
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
