# Plan: ai.reference_fx_analysis - Reference Mix Analysis: separate a reference, estimate each stem's effects and space, apply them with our plugins

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-21
Research: `brain/research/2026-11-21-reference-fx-analysis.md` (V = verified, A = assumed).
Inputs: `ai.neural_models` (§1.2 NC rule, G2 separation #1102, G3 predictor, trainer #1103),
`ai.tone_match_neural`, `ai.tone_match_drums_neural`, `ai.mix_space` (#1137), `ai.mix_balance`,
`ai.master`, `dsp.master_adaptive_eq`, `ai.presets_agent` (`sonora.preset/1`, ADR-0330),
`ai.agent_protocol` (#1140, `ssp/1`, ADR-0337/0338), `brain/research/2026-11-21-dense-rock-mix-anatomy.md`
(#1141, its gaps: wet/dry, correlation, M/S per style), `engine/control/include/sonora/space_measure.h`.

## 0. Decisions in one paragraph

One offline pipeline in `sonora-analyze`, command `sonora-analyze reference-fx`:
**reference file -> separation (G2) -> per-stem descriptors (classical DSP) -> optional neural
warm start -> analysis-by-synthesis search through OUR chain -> a per-stem report
`sonora.refx/1`** with a grade per effect (Exact / Matched / Approximate / Not reached, ADR-0324
vocabulary). The report becomes `sonora.preset/1` presets and an `ai.mix_space` style, and is the
ssp tool `analyze.reference_fx`, so the local agent applies it in closed loop with the hard
limits and one undo. Audio never leaves the machine; Claude sees numbers only. The MVP has no
network at all: width, reverb, delay and dynamics per separated stem by classical DSP plus the
search. The inverse network (blind reverb type, modulation, doubling) is the second group,
trained only on synthetic renders of our own plugins. ADR-0339 (contract: report, pipeline,
grades, privacy), ADR-0340 (inverse estimator model and its synthetic training).

## 1. Goal and user experience  (architect)

Flow (owner): Mix Assistant > Space > "From reference...", or the agent: "faz a ambiência desta
mix como a referência X".
1. Pick a local file (WAV/BWF; FLAC converted, as `space_measure`). Hash cached in
   `$XDG_CACHE_HOME/sonora/refx/<sha256>/` (stems + report); the file name lives only in the
   owner's library (`~/.local/share/sonora/references.json`), never in the repo or a preset
   shipped in git.
2. Progress: Separating (minutes on CPU) -> Measuring -> Matching. Cancelable.
3. Report per stem (drums, kick, snare, toms, overheads/cymbals when available, bass, vocal,
   guitars, keys, other): each effect a row with value, unit, grade and the reason
   ("Approximate: guitar stem bleed estimated -9 dB").
4. "Apply" -> the `ai.mix_space` planner gets a `RefStyle` (per-role returns, decay, pre-delay,
   wet, width, delay) -> normal diff, one accept, one undo, loudness-matched A/B.
5. "Save as style/preset" -> `sonora.preset/1` with `provenance.kind = "owner_reference"`,
   saved in the owner's library only.

Honest promise (what we say in the UI and the report):
| Effect | Honest level on a separated stem |
|---|---|
| Stereo width, correlation, M/S per band, layer pan | Matched (classical, robust to leakage on drums/bass/vocal; Approximate on guitars) |
| Reverb decay per band, pre-delay, wet-dry | Matched on vocal/snare with gaps; Approximate in dense sections and on guitars |
| Reverb type (plate/hall/room/chamber) | Approximate (classifier, G-N); never "Exact" |
| Delay time (tempo-synced), feedback, wet | Matched when echo is audible on vocal/lead; else Not reached |
| Compression / parallel (crest, tempo of envelope) | Approximate (the master bus compression is baked into every stem) |
| Saturation / THD | Approximate (separation artefacts read as distortion); report only a class (clean/mild/heavy) |
| EQ (spectral curve per stem) | Matched (that is what tone match already does, ADR-0324) |
| Chorus / modulation / doubling, layer count | Not reached in MVP; Approximate with the network (G-N) |
Never promised: recovering the exact plugin/hardware used, anything on stems the separator does
not produce (rhythm vs lead guitar split is not separation, it is a pan/time heuristic, Approximate).

Out of scope: uploading audio; naming the reference's artist; MIDI; surround; a real-time version.

Acceptance: `sonora-analyze reference-fx --synthetic-fixture` on the in-tree synthetic mix
prints a `sonora.refx/1` report that validates against `docs/schemas/refx-1.schema.json` and
whose MVP rows meet §7 tolerances.

## 2. Design  (visual-designer)

One panel inside the Mix Assistant window (not a new window): file picker, progress steps,
table per stem (effect, value, grade chip with the four colours of ADR-0324), Apply, Save as
style. NC-model label in the footer when an NC model took part (`ai.neural_models` §1.2 rule 2).
Deliverable: `docs/design/refx-panel.md`. Acceptance: spec reviewed; uses existing chips/colours.

## 3. Contracts and integrations  (architect + plugin-engineer)

### 3.1 Report `sonora.refx/1` (ADR-0339)
`common/analysis/include/sonora/analysis/refx_report.h` (neutral module, no platform headers,
ADR-0008 §1) + JSON schema `docs/schemas/refx-1.schema.json`:
- `reference`: `sha256`, `duration_s`, `sample_rate`, `tempo_bpm` (no file name, no path).
- `separation`: model name, `non_commercial` flag, per stem `leak_db` estimate and `confidence`.
- `stems[]`: `role` (drums|kick|snare|toms|cymbals|bass|vocal|guitar|keys|other), `effects[]`
  each `{kind, params{...}, grade, reason, method: dsp|net|search}`; kinds: `reverb`, `delay`,
  `modulation`, `width`, `dynamics`, `saturation`, `eq`, `density`.
- `chain[]`: the found parameters of OUR processors (by stable plugin id + param id), the
  search distance, iterations, time.
- `unreached[]`: `"not reachable with the native chain: missing X"`.
Pipeline interface `ReferenceFxAnalyzer` with injected `StemSeparator` (ADR-0165), `FxDescriptor`
set, `ChainRenderer` (the tone-match batch render, ADR-0309 method b) and `Searcher` (CMA-ES of
ADR-0309); fake implementations for each; contract test round-trips the schema.

### 3.2 ssp tool (additive to `ssp/1`, ADR-0337 rules)
`analyze.reference_fx(path_or_library_id, roles?, budget_s?) -> sonora.refx/1` and
`plan.propose(space, from_refx=<report id>)`. Additive tool in `docs/protocol/ssp/v1/`; no engine
wire change: **no protocol number** (the analysis runs in `sonora-analyze`, the apply uses the
110 ops already decided). If ssp/1 is not merged when C1 starts, C1 ships only the schema and the
tool lands with the ssp server slice.

### 3.3 Privacy rule (ADR-0339 §privacy, binding)
Reference audio and stems stay in the cache dir (mode 0700); never sent to Claude, never in a
preset, never in logs; the agent request carries the report JSON only. Test: the ssp tool output
schema has no audio or path field (schema test) and the agent payload builder rejects a field
named `path`/`audio`.

Reserved numbers: ADR-0339 (contract, report, grades, privacy), ADR-0340 (inverse estimator +
synthetic training). Format `sonora.refx/1`. Protocol: none (110 stays `ssp/1`'s).
Acceptance: C1 PR = ADR-0339, header, schema, fakes, contract test; merged first.

## 4. DAW core  (rt-engineer)
N/A - offline analysis in `sonora-analyze`; apply goes through `ai.mix_space` planner ops and
the ssp `agent.control` path, no new engine op. The one engine-side touch is the `RefStyle`
input to the space planner, owned by `ai.mix_space` (amendment asked of its owner, §11).

## 5. Plugins, DSP, host  (dsp-engineer)

### 5.1 Separation pipeline (uses G2 #1102)
- Stage A: htdemucs 4-stem fine-tuned (vocal/drums/bass/other; best vocal/other SDR, V) and the
  6-stem model for guitar/piano (V: no published guitar SDR, "okay"; piano heavy bleed). Default:
  run both when installed, take vocal/drums/bass from 4-stem, guitar/keys from 6-stem.
- Stage B drums: no cleared drum-piece separator (V); default = our own classical split of the
  drum stem: onset-classified kick/snare/tom/cymbal masks (spectral bands + transient shape, the
  `ai.tone_match_drums` detectors), graded Approximate; an NC drum-piece model only through
  §1.2 rule 3 (external tool / own ONNX) later.
- No model installed: HPSS fallback (percussive/harmonic only) and every row capped at Approximate.
- Separation quality without ground truth: leakage estimate per stem = energy of the stem
  correlated with the other stems' envelopes (cross-stem envelope correlation) -> `leak_db`;
  `leak_db > -12` caps the stem's grades at Approximate, `> -6` at Not reached for time-based
  effects. Validated against Slakh/synthetic mixes where truth is known (R2).
- Budget (A, measure R1): CPU only (the 3050 has no working CUDA), 4-stem + 6-stem on a 4-min
  song assumed 4-10 min, peak RSS <= 4 GB; separation once per reference (cache by sha256).

### 5.2 Descriptors per effect (classical, `common/analysis/refx/`, one file per effect)
| Effect | Measured by DSP | Needs a model | Difficulty on separated stem |
|---|---|---|---|
| Reverb | Schroeder decay per octave (125 Hz-8 kHz) on gaps, EDT, pre-delay, DRR->wet (reuse `space_measure`), return HP/LP cut = band where decay vanishes | type plate/hall/room/chamber; decay without gaps (dense sections) | high: other instruments' tails leak; few clean gaps in dense rock |
| Delay | onset-strength autocorrelation, lag snapped to tempo, feedback = ratio of successive repeat peaks, wet | none for MVP | medium: works when repeats are audible |
| Modulation/doubling | L/R cross-correlation peak lag (Haas 5-30 ms), pitch jitter between channels (cents), modulation rate from correlation-over-time spectrum | blind chorus rate/depth vs natural double-tracking | very high: separation smears both |
| Width | correlation (mean, 5th pct), M/S ratio per 1/3-octave, Haas lag, layer pan histogram (per-bin pan index) | none | low-medium |
| Dynamics/parallel | crest factor, short-term loudness range, envelope attack/release by onset fit, transient-to-body ratio (parallel signature) | none | medium (master bus baked in) |
| Saturation | harmonic-to-fundamental on sustained notes, spectral flatness above 5 kHz | class only | high (artefacts) |
| EQ | 1/3-octave long-term spectrum (tone-match descriptor, ADR-0324) | none | low |
| Density | layer count estimate from pan histogram peaks + inter-channel decorrelation per band | yes (G-N) | high |

### 5.3 Analysis by synthesis
- Input to render: owner's dry track of that role when the session has one (best), else a
  neutral test signal of the role (pink-noise bursts + our synthetic DI clip).
- Chain: our processors only (Space reverb, Echo, Chorus, Widener, Compressor, EQ, Saturator),
  the ones `ai.mix_space` already routes; parameters bounded by `ai.mix_space` hard limits
  (wet <= -10 dB under dry, returns power sum <= -8 dB, return low cut >= 150/250 Hz).
- Warm start: classical values from 5.2 (MVP) or the inverse network (G-N).
- Search: CMA-ES (ADR-0309 searcher), metric = weighted sum of normalised descriptor distances
  of 5.2 (decay per band in log, pre-delay ms, wet dB, correlation, M/S per band, crest dB,
  spectrum dB), each weighted by the stem row's confidence; optional effects-encoder distance
  only after R4 shows it agrees with ours.
- Budget: 60 s per stem, 400 renders max, 10 s excerpt chosen as the loudest stable section;
  deterministic seed.
- Grade: Matched when every descriptor is within its §7 tolerance; Approximate within 2x;
  else Not reached with `unreached` naming the missing piece ("no plate algorithm with decay
  below 0.4 s", "chorus depth limit").

### 5.4 Inverse estimator (ADR-0340, group G-N)
- Model: small CNN on log-mel + inter-channel features of a 6 s window, heads: reverb type (4),
  decay per band (6), pre-delay, wet, chorus rate/depth/delay, detune cents, double/no-double,
  layer count. Target < 2 M params, < 8 MB ONNX, < 200 ms per window on one core (A).
- Data: synthetic only. Dry sources CC BY 4.0 (Guitar-TECHS, E-GMD, Slakh2100, VocalSet;
  licences in `2026-11-20-open-models-licences.md`), rendered by `neural-render` (#1103 S2b)
  through our chains with random known parameters -> 100 k pairs of 6 s; augmentations: mix
  other stems at -20..-6 dB, master-bus compression, then **separate the synthetic mix** and
  estimate on the separated stem to measure degradation.
- Training on CPU (`training/` #1103): ~100 k x 6 s features precomputed (~15 GB, A), 30-60
  CPU-hours per run (A: measure first epoch); the 3050 is not counted on.
- Weights trained by us on CC BY data: `cleared` in the ADR-0066 manifest, card in
  `brain/models/` (ADR-0321/0323). Default: int8 under 2 MB so it ships in git; if it cannot
  meet §7 at 2 MB it becomes a per-machine asset fetched by sha256 (the > 2 MB rule).

Acceptance: §7 suites `dsp_refx_*` pass in `SONORA_DSP_QUICK=1` under 60 s Release, reachable
from `sonora_portable`.

## 6. UI  (ui-engineer)
The §2 panel in the Mix Assistant window, bound to `sonora.refx/1` (reads the report JSON
written by `sonora-analyze`, launched as a child process as tone match does). Files:
`app/ui/mixassist/refx_panel.*`. Acceptance: UI test loads a fixture report and shows rows,
grades and NC label; Apply produces the space plan with `from_refx`.

## 7. Tests  (tester)
Labels `analysis`, `dsp`; suites named `dsp_refx_*`.
- T1 per-effect known truth on clean synthetic stems (rendered by our plugins): reverb RT60 per
  band within 10 % (0.3-4 s), pre-delay +-3 ms, wet +-2 dB; delay time +-1 ms, feedback +-0.1;
  correlation +-0.05, M/S per band +-1.5 dB, Haas lag +-0.5 ms; crest +-1 dB; spectrum
  +-1.5 dB per 1/3 oct (ADR-0324 Matched gate); chorus (G-N) rate +-20 %, depth +-25 %.
- T2 same on synthetic stems with -12 dB leakage: tolerances 2x, grade must drop accordingly.
- T3 on separated stems of a synthetic mix (needs the model; nightly `slow`, skips with a
  message when no weights): records degradation, asserts grades never claim Matched beyond T2.
- T4 search: converges to the known chain on 5 fixtures; honest failure fixture (effect outside
  our chain) yields Not reached + `unreached` text.
- T5 inverse network (G-N): held-out recovery on clean vs separated stems, numbers in the card.
- T6 determinism: same file + seed -> byte-identical report.
- T7 time/memory: analysis of a 30 s fixture with fake separator < 20 s, RSS reported.
- T8 privacy: schema has no path/audio fields; payload builder refuses them.
- Owner listening: `planning/FINAL-ACCEPTANCE.md` line "Reference FX: three owner references
  (local, unnamed in repo), Apply, A/B; owner judges space/width close" .
Local CI contexts: `tools/local-ci.sh --dry-run` pasted in each slice PR.

## 8. QA  (tester)
Run on the synthetic session of `ai.mix_space` §7 with a synthetic reference rendered from a
known style; Apply; check the diff, the undo, the A/B gain match; cancel mid-separation; run
with no model installed (HPSS fallback, grades capped); agent run through ssp fake client.

## 9. Quality checks
No RT code. ASan on `dsp_refx_*` (nightly). Files < 500 lines: one descriptor per file. Review
focus: grades never overclaim; privacy rule; no names. Docs: `docs/user/reference-fx.md`.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`; ADR-0007 DAG
(`common/analysis` neutral, no platform header); ADR-0011/0004 no brand or artist names.

## 11. Dependencies and order

Delivery grouped by context, three PRs after the contract:
C1 contract -> PR-1 MVP (analysis + apply, classical) -> PR-2 agent tool -> PR-3 network (G-N).

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| C1 ADR-0339, `refx_report.h`, schema, fakes, contract test | plugin-engineer | M | high (contract) | opus | feat/refx-contract | main | ADR-0339, `common/analysis/include/sonora/analysis/refx_*`, `docs/schemas/refx-1.schema.json` |
| S1 descriptors width/reverb/delay/dynamics/EQ (+ space_measure reuse) | dsp-engineer | L | med | sonnet | feat/refx-desc | C1 | `common/analysis/refx/*` |
| S2 separation orchestration (4+6 stem, drum-piece classical split, leakage, cache) | dsp-engineer | M | med | sonnet | feat/refx-sep | C1 + G2 #1102 on main | `sonora-analyze` refx cmd |
| S3 analysis-by-synthesis + grades + `unreached` | dsp-engineer | M | med | sonnet | feat/refx-search | S1 | `common/analysis/refx/search*` |
| S4 apply: `RefStyle` into `ai.mix_space` planner + preset export | rt-engineer | M | med | sonnet | feat/refx-apply | C1 + mix_space merged | planner input, presets |
| S5 UI panel | ui-engineer | M | med | sonnet | feat/refx-ui | C1 | `app/ui/mixassist/refx_panel.*` |
| S6 tests T1-T4, T6-T8 + QA | tester | M | med | sonnet | feat/refx-tests | S1-S5 | `common/analysis/tests/refx_*` |
| PR-2 ssp tool `analyze.reference_fx` + `plan.propose(from_refx)` | plugin-engineer | M | med | sonnet | feat/refx-ssp | PR-1 + ssp server on main | `tools/agent/`, `docs/protocol/ssp/v1/` |
| PR-3a ADR-0340, `neural-render` refx chains, dataset build | dsp-engineer | M | med | sonnet | feat/refx-data | PR-1 + #1103 | `training/refx/` |
| PR-3b inverse model train, card, ORT warm start, T5 | dsp-engineer | L | med | sonnet | feat/refx-net | PR-3a | model, card, manifest |

Integrator for PR-1: dsp-engineer of S3. PR titles: C1 "contracts: reference FX report
sonora.refx/1 (ADR-0339)"; PR-1 "ai: reference mix analysis MVP - separate, measure width/
reverb/delay/dynamics per stem, apply as space style"; PR-2 "ssp: analyze.reference_fx tool";
PR-3 "ai: inverse FX estimator trained on synthetic renders (ADR-0340)".
MVP the owner uses first = PR-1 (drums + vocal + bass reverb/delay/width/dynamics, guitars
width+EQ, all classical). First deliverable slice: C1.
Amendments asked: `ai.mix_space` owner to accept a `RefStyle` input (superset of
`ReverbDelayReference`) - default yes, done in S4; `ai.presets_agent`: provenance kind
`owner_reference` (additive enum, ADR-0330 owner).

## 12. Risks and open questions
| Question | Recommended default |
|---|---|
| Separation CPU time/memory unknown (R1) | Assume 10 min, 4 GB; show progress, cache; measure before PR-1 merges |
| Guitar stem quality (R2) | Guitars: width + EQ only Matched-capable; reverb/modulation Approximate |
| Drum-piece separator licence | Classical split of the drum stem; NC model only as external tool later |
| Effects-encoder weights licence/ONNX (R3) | Not used until R3 + R4 pass; optional distance term |
| Master-bus compression contaminates per-stem dynamics | Report relative dynamics (stem vs mix) and grade Approximate |
| Inverse net does not beat classical warm start | Keep classical; ship the net only if T5 beats it by 20 % search-iterations |
| Owner has no dry track of the role | Render a role test signal; grade capped at Approximate |
| Reference file names in repo | Never: library JSON in XDG data dir only; fixtures synthetic |

## 13. Done =
- [ ] C1 merged (ADR-0339, schema, fakes, contract test)
- [ ] PR-1 merged: report on synthetic fixture meets §7 T1/T2/T4/T6/T7/T8
- [ ] PR-2 merged: agent applies a reference style through ssp with one undo
- [ ] PR-3 merged or recorded as not beating classical (ADR-0340 outcome)
- [ ] owner listening line in `planning/FINAL-ACCEPTANCE.md`
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
