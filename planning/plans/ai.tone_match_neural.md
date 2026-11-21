# Plan: ai.tone_match_neural - Tone Match as a final product: a neural model that reproduces a reference guitar tone in real time

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-20
Amends: `planning/plans/ai.tone_match_plugin.md` (ADR-0309) and the order of
`planning/plans/ai.neural_models.md` (ADR-0321). Research:
`brain/research/2026-11-20-neural-tone-match.md`,
`2026-11-20-guitar-tone-matching.md`, `2026-11-20-neural-models-for-plugins.md`,
`2026-11-20-open-models-licences.md`.
Binds: ADR-0011 §3.3/§3.5/§4.2, ADR-0066, ADR-0069, ADR-0111, ADR-0165,
ADR-0309, ADR-0321, ADR-0061, ADR-0008 §1.

Owner, 2026-11-20: "the guitar Tone Match is not an MVP: it must be a final
product, with a neural network, reproducing EXACTLY the tone of a guitar".

Amended 2026-11-21 by `ai.agent_protocol` (ADR-0337, ADR-0338): exposed as ssp `plan.propose(tonematch-neural)` / `analyze.run(tonematch-neural)` (ai.agent_protocol T4); the window flow is unchanged.

## 0. What changes, in one paragraph

The product is a native plugin, **Tone Match**, whose core is a neural amp
model (NAM-class WaveNet or LSTM, run by `common/dsp/neural`, class E) fitted
offline to the reference. The ADR-0309 CMA-ES search over native chains
(PR-B, in development) is **not discarded**: it becomes the baseline (score
to beat), the warm start (teacher for the first training epochs), and the
fallback (when no model can be trained, or the model does not beat it). The
"saturator-only MVP by CLI" stops being a deliverable to the owner; it stays
an internal milestone.

## 1. Goal and user experience  (architect)

### 1.1 What "exactly" means, honestly

Three reference cases, three promises. The window shows which case it is in
and the tier it reached; it never shows a better word than the measurement.

| Case | Input the owner gives | What can be equal | Tier name shown | Gate (all on the region, loudness-normalised, 48 kHz) |
|---|---|---|---|---|
| **C - Capture** (exact) | DI + wet of the **same performance** (a reamp, or a session's dry + amp tracks) | the device chain between DI and mic: sample-level | **Exact capture** | ESR <= 0.02 on held-out 20 % of the pair; 1/12-oct spectrum <= 0.5 dB; H2..H7 each <= 1 dB; crest <= 0.5 dB |
| **S - Isolated stem** | a guitar-only stem (no DI) + the owner's own DI | the rig's spectrum, distortion character and level dependence, dynamics; not the strings, pickup, hands or performance | **Matched** | spectrum <= 1.0 dB; MFCC <= 1.5; H2..H7 each <= 2 dB, odd/even <= 1.5 dB; distortion slope <= 1.5 dB/10 dB; crest <= 1.0 dB, decay <= 15 %; fizz <= 1.5 dB |
| **M - Mixed song** | a full mix + the owner's DI | approximation only: separation residue, mix-bus processing, room and other instruments are not recoverable | **Approximate** | ADR-0309 tolerances unchanged (1.5 dB spectrum, 3 dB harmonics...) |

- When a gate is missed the tier drops one step, per feature, and the row
  says why: "Distortion: residual 3.4 dB - beyond what the model reached"
  or "separation residue: the guitar stem is not clean (bleed -14 dB)".
  Below the M gate the verdict is **Not reached**, and the plugin keeps the
  best of {neural, native chain}; it never claims a match.
- Case S and M cannot be scored by ESR: there is no aligned truth (research
  note). Their "exact" is distribution-level; this is the technical truth and
  the help text says it.
- The design still chases the maximum: case C is promoted in the UI ("have
  the dry track? give it for an exact capture"), and in case S/M the fit
  never stops at the native-chain result if the neural model scores better.
- Owner measures: (1) the metrics above, in the report and the window;
  (2) blind ABX in-app (§1.3) between reference region and DI-through-model
  for C; for S/M a blind "same rig?" preference test on a phrase the owner
  plays matching the reference part. Results go to
  `planning/FINAL-ACCEPTANCE.md`.

### 1.2 Flow (Tone Match plugin window; spec `docs/design/tone-match.md` amended)

1. Insert **Tone Match** on a guitar track (native plugin; the window opens
   from its editor, and from the insert menu as today).
2. Drag the reference. Optional second drop zone **"Dry (DI) of the same
   take"**: if given, mode C; else S or M chosen by a detector
   (guitar-dominance score) with an operator override "This is a mix".
3. Region: 5-30 s, suggested as in ADR-0309; in mode C the region covers both
   files, aligned by cross-correlation (shown as an offset in ms).
4. Mode M: isolation runs (ML separator `ai.neural_models` G2 when installed,
   NC label shown; HPSS fallback, with the warning "fallback isolation:
   expect Approximate at best").
5. "Play 20 s" (modes S/M): DI recorded as a normal take (unchanged).
6. **Match**: baseline search (ADR-0309) first (about a minute), then the
   neural fit. Progress bar with phase (Baseline / Warm start / Fitting /
   Verifying), live feature rows, ETA, **Cancel** (keeps the best model so
   far if it beats baseline) and "Stop when good enough" (default on: ends
   at the tier gate).
7. Result: tier badge, per-feature rows, "neural vs native chain" scores.
   A/B: reference / DI-through-model, loudness matched (LUFS-S on region),
   and a third button "native chain" for comparison.
8. Post-model controls on the plugin (real-time): Input, Gate (threshold),
   Model (the fitted one; eco variant switch), Cab IR (off when the model
   already includes the cab - default off in modes S/M/C since the reference
   is miked), 4-band trim EQ, Output, Mix. Every one is a normal automatable
   parameter.
9. Save: the model is stored **in the session** (§3) and travels with it;
   "Save as Tone preset" copies it to the user library with its card.
10. "Apply native chain instead" remains (ADR-0309 Apply, one undo step).

Out of scope: naming an artist/band/song/product (ADR-0011); cloud calls;
real-time continuous re-matching while playing; training from a reference
whose case cannot be detected (refused with a message); stereo models.

Acceptance: §13 checklist; the synthetic suite §7 green; owner ABX entries.

### 1.3 Product acceptance ("final product", goes to `planning/FINAL-ACCEPTANCE.md`)

- [ ] C: three owner reamps (clean, crunch, high gain) reach **Exact capture**;
      ABX by the owner 16 trials each, not distinguishable (p > 0.05).
- [ ] S: three isolated stems reach **Matched**; owner "same rig?" >= 4/5.
- [ ] M: three mixes reach **Approximate** with ML separation; the window's
      residual text matches what the owner hears.
- [ ] Fit time within budget (§3.4) on the owner host, cancel works, a
      cancelled fit leaves the session untouched.
- [ ] Session reload restores the tone bit-exactly (same model sha256,
      same output) on the owner host, and offline (no network).
- [ ] Four instances + 200 ms IR inside class E or the eco variant loads.
- [ ] A missing/corrupt model file: plugin loads bypassed with a visible
      message, never silence while recording (ADR-0011 §3.5 refusal rule).

## 2. Design  (visual-designer)

Amend `docs/design/tone-match.md` (already on main, PR #1079): second drop
zone "Dry of the same take", mode chip (Capture / Isolated / Mix), tier badge
(Exact capture / Matched / Approximate / Not reached), two-phase progress
with ETA, Cancel / Stop-when-good-enough, A/B/C buttons, neural-vs-chain
score line, NC tag rules unchanged. Plugin faceplate: `docs/design/tone-match-plugin.md`
(new): compact amp-like strip, our own look (design-faceplates rule).
Acceptance: both specs list every state of §1.2; no brand or artist name.

## 3. Contracts and integrations  (architect + plugin-engineer)

Reserved: **ADR-0323** (contract: Tone model asset, plugin state, session
storage, analyzer/trainer report), **ADR-0324** (method: combined neural fit,
losses, gates). Protocol: **none** expected; 107 is held only if the UI needs
an engine query the plugin state cannot carry (default: not needed; the UI
spawns `sonora-analyze`/`tools/train` as `ui/beat` does). No new file format:
see §3.2.

### 3.1 Architecture (decision for ADR-0324)

| Option | Cost | Risk | Reaches | Role |
|---|---|---|---|---|
| (a) fine-tune a pretrained NAM-class model per reference, unpaired losses | M-L | med-high (unpaired convergence) | S/M: distribution-level match beyond any native chain | **core of modes S/M** |
| (b) tone-embedding-conditioned general model (+ optional tune) | XL + large multi-amp corpus | high (research grade, 2 unseen amps evaluated) | zero-shot seed | **deferred**: later item `ai.tone_embedding`; may replace the base-model picker of (a) |
| (c) paired capture (DI + wet of one take) | M (pipeline of `ai.neural_models` G1) | low | sample-exact | **mode C, the only "exact"** |
| (d) differentiable native-chain identification | M | med | same ceiling as CMA-ES | **rejected**: CMA-ES (ADR-0309) already reaches that ceiling gradient-free on our real C++ processors; a differentiable re-implementation would duplicate them and drift |

Combined pipeline for S/M (offline, `training/` + `sonora-analyze`):
1. **Baseline**: ADR-0309 CMA-ES chain on the owner's DI (PR-B) -> score B.
2. **Base model pick**: nearest of the base library (feather models trained
   by us, §3.3) by ADR-0309 FeatureSet distance to the reference.
3. **Warm start (pseudo-pairs)**: owner DI -> baseline chain = teacher wet;
   distil into the base model for a few hundred steps (paired MSE+ESR).
   This puts the network at score B, so it can only improve on it.
4. **Unpaired fine-tune** against the reference stem region: multi-resolution
   STFT log-magnitude on long-term averages (distribution, not alignment),
   differentiable ADR-0309 features (harmonic ratios on detected sustains,
   level slope, crest, flatness), a light adversarial term (multi-scale
   discriminator, Wright 2023 / Chen 2024) and a teacher-anchor term that
   decays (keeps it from drifting into artefacts).
5. **Verify**: run the exported file through the C++ kernel (the shipped
   path, not PyTorch), score the §1.1 features; keep the better of
   {neural, chain}. Write report + card.
Mode C: step 4 is replaced by NAM-style paired training (ESR + MR-STFT) on
the aligned pair; steps 2-3 still warm-start.

Real time (plugin): only inference in `common/dsp/neural` (WaveNet/LSTM
kernels already on main), class E, no ORT on the audio path. Offline: PyTorch
in `training/` (container, pinned lock, ADR-0321), ORT only for separation and
feature models in `sonora-analyze` (ADR-0066).

Architecture size: **feather WaveNet** default (155/353/418 us generic, 89 us
p50 AVX2: fits class E on a quiet machine, `ampcab.budget` rerun still open);
**eco variant** LSTM 1x16 or nano distilled from the same fit, produced
always, chosen automatically when feather is refused at load (ADR-0011 §3.5).
"Standard" and stacked 0.7 models are never produced (miss class E).

### 3.2 Model file and storage (contract ADR-0323)

- File: **`.nam` JSON, version 0.5.x/0.6.x subset that our reader accepts**
  (WaveNet, LSTM), metadata `training` filled. Decision: no new "A2" format.
  Why: the reader, the class E table and the parity tests exist for it; a new
  format costs a reader, a validator and a migration for nothing the
  network needs. If NAM's "A2" is a newer architecture worth running
  (assumption in the research note), it is an amendment adding a reader,
  gated by class E.
- Sidecar card `<sha256>.card.json` (ADR-0069 + ADR-0321 `training` block)
  plus a `tonematch` block: `mode` (capture|isolated|mix), `reference_sha256`
  (never the file name beyond the report echo, never the audio),
  `di_take_id`, `region`, `base_model_id`, `separator_id` + licence,
  `baseline_score`, `scores`, `tier`, `eco_variant_sha256`, `licence_label`
  (NC when any input weight/dataset is NC; then the session is marked NC too).
- Storage: `<session>/assets/tonematch/<sha256>.nam` + card (+ eco file).
  Plugin state stores only `sha256` and relative path. Save/Save As/backup
  copy the asset like audio files; a missing asset at load -> plugin bypassed
  with message, take recording unaffected. Content-addressed: same sha never
  rewritten. This is the high-risk part (storage): it reuses the session's
  asset copy path, no new writer.
- Reproducible: same data hashes + config hash + seed give a model passing
  the same gates (GPU is not bit-exact; ADR-0321). The stored file is the
  truth, never re-trained on load.

### 3.3 Plugin load/validate (RT rules)

Parse, validate (version, architecture, weight count, finite values), build
kernels and run the class E benchmark on the **message/loader thread** during
state-set/prepare; publish by atomic pointer swap of a fully built model;
the old one is released by the existing deferred-release path, never on the
audio thread. Refused (over class E, invalid): eco variant tried, else
bypass + message. The audio thread only reads the current pointer.

### 3.4 Data, compute and time budget

- Host (read 2026-11-20): i7-11800H 16 threads, 61 GB, RTX 3050 Laptop GPU.
  Default device CUDA; CPU fallback automatic.
- Budget per reference (assumed, researcher measures, research note):
  **Fast** 10 min GPU / 45 min CPU (default), **Best** 30 min GPU. Hard cap
  enforced by the trainer; progress lines JSON on stdout (phase, step, loss,
  feature scores, eta_s); SIGTERM = cancel, keeps best checkpoint.
- Base library (step 2): feather models trained by us on (i) renders of our
  natives (`neural-render`, ADR-0321 S2b), (ii) Guitar-TECHS (CC BY 4.0) and
  GuitarSet (CC BY 4.0) DI as input material, (iii) NC datasets/weights for
  the owner's personal use only (IDMT-SMT-Guitar class licences, captures
  whose licence allows personal use): per-machine, never committed, NC label
  propagates (ADR-0321 `check_shippable`). Clean-licensed base models <= 2 MB
  may be committed; NC never.
- Separation: htdemucs/Open-Unmix via ORT (G2), NC allowed per machine; HPSS
  fallback caps the tier at Approximate. Influence measured (research note).

Acceptance: ADR-0323 merged with headers (`ToneModelAsset`, card `tonematch`
block parse/write, plugin parameter ids/state), trainer CLI contract
(`tools/train.sh tonematch` args + JSON progress schema), report keys,
fakes (fake trainer emitting progress, fake asset) and contract tests.

## 4. DAW core  (rt-engineer)

Session asset copy for `assets/tonematch/` on Save/Save As/backup and load
check; plugin-state reference resolution. No RT path change beyond the
plugin. Acceptance: save/reload/backup round trip test; missing asset test.

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

- `plugins/native/tonematch/` processor: gate -> input -> neural model ->
  optional IR (cab convolver of ampcab) -> 4-band trim EQ -> output/mix;
  mono in, stereo out. Reuses `common/dsp/neural`, ampcab's `.nam` reader and
  IR path, the EQ biquads; no copy. CPU class E for the whole plugin.
- Loader per §3.3; eco auto-switch; message on refusal.
- `training/tonematch/`: steps 1-5 of §3.1, export through the existing
  `.nam` writer, parity check against the C++ kernel (`neural-render`).
- `sonora-analyze tonematch --neural`: orchestrates baseline -> trainer ->
  verify, writes report + card (reuses PR-B features, renderer, report).
Acceptance: class E measured (p99.9/max, quantum 128) for feather and eco on
the owner host via `ampcab-budget`; parity §7.

## 6. UI  (ui-engineer)

`ui/tone_match/**` amended per §1.2/§2, bound to ADR-0323 (report keys,
progress schema) and the plugin's parameters. Starts from the contract
branch with the fake trainer. Acceptance: states of the spec reachable with
the fake; cancel kills the child process and leaves the session unchanged.

## 7. Tests  (tester)

Labels: `analyze`, `native_tonematch`, `dsp_neural`; Python tests in
`training/tests` run by `tools/train.sh test` (CPU, QUICK).
- **Known-truth synthetic suite** (no ear, no hardware): truth chain = one
  of our natives/self-captures; reference = truth(DI_A) (and mixed with
  synthetic drums/bass for M); owner DI = DI_B (different performance);
  evaluate the fitted model on held-out DI_C against truth(DI_C).
  Gates (starting values, tuned by results, ADR-0324): mode C ESR <= 0.02;
  mode S ESR <= 0.10 and §1.1 Matched features; mode M Approximate
  features; neural score >= baseline score on every case (never worse).
- **Parity**: PyTorch forward vs C++ kernel on the exported file, max abs
  error <= 1e-4 on 10 s of signal (feather and eco).
- **Goldens**: 3 small committed clean-licensed fitted models (<= 2 MB),
  output hash/tolerance regression through the plugin.
- **RT**: class E budget test (timing label, RUN_SERIAL); RTSan on the
  plugin process; swap during playback test (no alloc on audio thread).
- **Honest failure**: unreachable target (reverb-drenched mix, wrong
  instrument) -> Not reached + chain kept; corrupt/missing/oversize model ->
  bypass + message; NC propagation test (NC base -> NC card and session).
- QUICK mode keeps each suite under 60 s (tiny steps, nano model).

## 8. QA  (tester)

Owner host: the three cases with real files; cancel mid-fit; reload offline;
four instances; NC label visible; remove the asset file and reload.
FINAL-ACCEPTANCE lines of §1.3 added by the coordinator's chore PR.

## 9. Quality checks

RT audit (rt-safety-auditor, opus) on the plugin and loader; RTSan/ASan on
`native_tonematch`; class E numbers in the PR; files <= ~500 lines (trainer
split by step); review focus: storage copy path, swap/release, NC propagation.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`; ADR-0008 §1 (neutral modules:
no platform header; CUDA only inside `training/`, never in the engine).

## 11. Dependencies and order

Order across plans (decision):
1. ADR-0309 **PR-B** (CMA-ES, in development): continues unchanged; it is
   the baseline, teacher and fallback. Add only the batch render API
   (`render(settings[], clip) -> features[]`) already requested.
2. `ai.neural_models` **G1 PR-B** (training pipeline + tube-drive
   self-capture): **stays first**, not moved behind Tone Match. Why: it is
   the paired trainer, the export and the C++ parity, i.e. exactly mode C
   and step 3 of §3.1; with known truth it is the cheapest proof that the
   pipeline is right. Its tube-drive card is a side product, not a delay.
3. **N0 contract** (this plan) - can start now in parallel with 1-2.
4. **N1 trainer** and **N2 plugin** in parallel from N0 (N1 needs G1 PR-B on
   main). G2 separation (ai.neural_models) in parallel; mode M waits for it
   only for its top tier (HPSS fallback otherwise).
5. **N3 UI**: ADR-0309 PR-C (window) lands first as is; N3 amends it.
6. The predictor `ai.tone_match_predictor` (G3, ADR-0310) drops behind this
   item: the neural fit supersedes its purpose for guitar (it stays for
   drums/vocal heads). The tone-embedding model (option b) is a later item.

| Slice | Agent | Diff | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| N0 contract: ADR-0323 asset/state/storage/report, ADR-0324 method, fakes, tests | plugin-engineer | M | high (contract, storage) | opus | feat/tmn-contract | main | ADR-0323/0324, `plugins/native/tonematch/include`, ampcab card src, analyze include, `training/tonematch/schema*` |
| N1a trainer: warm start + unpaired fine-tune + paired mode | dsp-engineer | L | med (a tool) | sonnet | feat/tmn-train/fit | N0 + G1 PR-B | `training/tonematch/**` |
| N1b base library + datasets manifest (clean committed, NC per machine) | dsp-engineer | M | med | sonnet | feat/tmn-train/base | N0 | `training/tonematch/base*`, manifests |
| N1c analyze orchestration `--neural`, verify through C++ | plugin-engineer | M | med | sonnet | feat/tmn-train/analyze | N0 + PR-B | `plugins/analyze/src/tonematch_neural*` |
| N1d tests §7 synthetic + parity + honest failure | tester | M | med | sonnet | feat/tmn-train/tests | N0 | `training/tests`, `plugins/analyze/tests` |
| N2a plugin processor + loader + swap + eco | rt-engineer | L | high (RT path) | opus | feat/tmn-plugin/proc | N0 | `plugins/native/tonematch/**` |
| N2b session asset copy/backup/missing | rt-engineer | M | high (storage) | opus | feat/tmn-plugin/session | N0 | session asset code + tests |
| N2c RT tests, class E budget, goldens | tester | M | med | sonnet | feat/tmn-plugin/tests | N0 | `plugins/native/tonematch/tests` |
| N3a design amendments | visual-designer | S | low | haiku | feat/tmn-ui/design | main | `docs/design/tone-match*.md` |
| N3b UI window + plugin editor | ui-engineer | L | med | sonnet | feat/tmn-ui/window | N0 (fake) | `ui/tone_match/**` |

PRs grouped by context (CI budget, owner 2026-11-04): **4 PRs**.
1. N0 "contracts: Tone Match neural model asset, plugin state and trainer report (ADR-0323, ADR-0324)".
2. N2 (N2a+b+c) "plugins: Tone Match neural plugin - real-time model, session asset, eco (ai.tone_match_neural)". Integrator: rt-engineer.
3. N1 (N1a-d) "training/analyze: Tone Match neural fit - capture, isolated and mix modes (ai.tone_match_neural)". Integrator: dsp-engineer. Lands after G1 PR-B and ADR-0309 PR-B.
4. N3 (N3a+b) "ui: Tone Match neural flow - capture mode, tiers, progress, A/B/C (ai.tone_match_neural)". Integrator: ui-engineer. Lands last; it is the one that makes the feature end to end, so N1/N2 may only be opened when the CLI + plugin path works end to end (load a fitted model from the report by hand).

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Unpaired fine-tune does not beat the chain | keep chain (never worse), report "Not reached by the network"; tune losses in ADR-0324; case C remains exact |
| Feather over class E on the owner host | eco variant (LSTM 1x16/nano) always produced; load picks it; researcher reruns `ampcab-budget` quiet |
| GPU absent/broken on another machine | CPU fallback with the 45 min cap; "Fast" uses nano |
| Fit time over budget | hard cap; best checkpoint kept; message "stopped at budget" |
| Reference is a known commercial record | allowed for personal use as analysis input; nothing of its audio is stored (only sha256), no artist name parsed or stored |
| NC weights or datasets used | per machine, NC label on card and session; distribution trigger of `ai.neural_models` §12 applies |
| Separation bleeds into the stem | tier capped by a bleed estimate; Approximate at best with HPSS |
| Cab IR on top of a miked reference doubles the cab | default IR off; on only by the operator |
| "A2" / NAM 0.7 models | not produced; amendment only after research shows benefit within class E |
| Stereo reference | mono sum for fitting; stereo width is out of the model |
| Protocol | none; 107 only if N3 proves it needs an engine query |

## 13. Done =
- [ ] N0 contract PR merged (ADR-0323, ADR-0324)
- [ ] every slice merged into its feature branch by the integrator
- [ ] §7 suites pass (commands and output in each PR)
- [ ] §8 QA done; §1.3 lines in FINAL-ACCEPTANCE (owner listening)
- [ ] §9 checks reported, class E numbers on the owner host
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
