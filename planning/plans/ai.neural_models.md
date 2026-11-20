# Plan: ai.neural_models - neural models for the plugins: infrastructure, catalogue and order

Status: approved
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-20
Owner request (2026-11-20): "precisamos de modelos neurais para os plugins,
inicie esses desenvolvimentos". Research note:
`brain/research/2026-11-20-neural-models-for-plugins.md` (verified vs assumed).
Binds: ADR-0011 (§3.3 neural captures only for amp/cab; §4.2 four tiers: real
time neural only through `common/dsp/neural`, general runtime per block
"nowhere"; §3.5 class E), ADR-0111 (LSTM kernel, `NeuralModel`, 1e-5 bar),
ADR-0152 (class E with 200 ms IR), ADR-0066 (ORT only in `sonora-analyze`,
manifest, sha256, never downloads, no silent fallback), ADR-0069 (capture
cards), ADR-0165 (StemSeparator, HPSS baseline), ADR-0309/0310/0311 (tone
match), ADR-0008 §1 (neutral modules), ADR-0061 (micro-build gate).
Reserved: **ADR-0321** (neural model lifecycle: training, provenance,
artifacts, validation). **ADR-0322** (first trained model: self-capture of
our own tube stage). **No protocol change** (next free stays 107, not
reserved). No session-format change.

## 1. Goal and user experience  (architect)

The owner hears a neural model we trained ourselves, end to end, in the
product, and every later model follows the same reproducible path.

First deliverable (group G1): in the Amp plugin's capture list the operator
picks **"Sonora Tube Drive (neural)"**, a NAM-class network we trained on
renders of our own physical tube stage (`plugins/native/tube`, triode model
of ADR-0011 §3.3). It plays in real time inside class E, beside the
physical original, so the owner can A/B "the circuit model" against "the
network that learned it". Nothing to download; the weights ship in git.

### 1.2 Licence decision for personal use (owner, 2026-11-20)

Owner: "Nada meu é comercial, então podemos usar." Weights and datasets with
non-commercial terms (CC BY-NC, CC BY-NC-SA, research-only) are allowed for
the owner's own machine. Facts: `brain/research/2026-11-20-open-models-licences.md`
(read its "Decisão do dono" first).

Rules:
1. NC weights are a **per-machine asset**: an ADR-0066 manifest entry with
   `sha256`, a model card in `brain/models/` stating the licence and the label
   "personal / non-commercial use". Never committed to git, never fetched by
   the image build of a public or distributed image, never uploaded.
   Only `cleared` weights are fetched by the image build.
2. The UI and every report (`--out` JSON, window footer) show the label
   "NC model" and the model name whenever an NC model took part in a result.
3. Code with no licence (all rights reserved) does not enter the repo, not
   even to read and port. It runs, if at all, as an external tool outside the
   tree. Applies to the LarsNet repo: its CC BY-NC weights may be used only if
   we obtain an ONNX file without using its code (open question for the
   researcher: is there a published export or an architecture description we
   can reimplement from the paper); otherwise as an external tool.
4. NC datasets (MUSDB18, MedleyDB...) may train or evaluate personal models;
   the resulting weights are NC-labelled, kept out of git (> 2 MB rule) and
   out of any distributed image. A card's `training.datasets[].licence` may
   carry an NC value; `validate_card` then requires the NC label.
5. Embeddings and codecs (MERT, EnCodec) are now permitted, but the technical
   recommendation stands: only adopt one when a measurement shows it beats the
   hand-built descriptor (research §4); permission is not a reason.

**Proposed amendment to ADR-0066 (accepted, not edited here).** Today
`weights_status` is `cleared` or `conditional`, and `conditional` models are
refused unless `allow_conditional_models` (ADR-0066 manifest table). An NC
model would fit `conditional` with a `training_data_note`, but then nothing
distinguishes "uncertain" from "known NC, owner accepted". Proposal, for the
architect to number when the contract PR (S1) is written: add the value
`non_commercial` to `weights_status`, with a mandatory `licence` text, loaded
only when the operator config has `allow_non_commercial_models` (a second
switch, default false), and a result field `non_commercial_models_used:
[names]` that drives rule 2. Schema 1 refuses unknown fields, so this is a
schema bump to 2 or a documented extension of the enum: decide in S1. Also an
audit command `sonora-analyze models --licences` that lists every manifest
entry that is not `cleared`, for the trigger in §12.

### 1.1 Catalogue: what gains from a network, and what does not

Decision (ADR-0321): two inference paths only, never a third.
- **Real time**: fixed-architecture kernels in `common/dsp/neural`
  (WaveNet, LSTM; `.nam`), amp/drive family only (ADR-0011 §4.2 row 2).
- **Offline**: ONNX Runtime inside `sonora-analyze` (ADR-0066 §2), `.onnx`.

| P | Model | Plugin / plan | RT or offline | Size | CPU budget | Training data | Decision |
|---|---|---|---|---|---|---|---|
| 1 | Self-capture of our tube stage (WaveNet feather 3 026 w, or LSTM 1x16; nano 842 w fallback) | Amp (`ampcab`), G1 | RT, `common/dsp/neural` | 15-70 KB `.nam` JSON | class E: p99.9 <= 250 us, max <= 500 us incl. 200 ms IR (ADR-0152). Measured on loaded host: nano 59/162/247 us, feather AVX2 89 p50 | Synthetic: our sweeps/noise/DI-like signals rendered through `tube` at fixed settings; ~10 min audio, generated | **Do first** |
| 2 | Chain-parameter predictor (reference features -> chain params), one trainer, three heads: guitar, snare/kick, vocal | `ai.tone_match_predictor` (ADR-0310), drums (ADR-0311), vocal_glue | Offline, ORT | MLP 3-4 layers, 50-300 k params, < 1.5 MB | < 20 ms per query on one core (assumed; measure) | Synthetic: random chain settings rendered by the tone-match render engine (ADR-0309 method b) on our own/free source clips; 50-200 k pairs | **Second**; warm start of the CMA-ES search, never replaces it |
| 3 | Owner hardware captures (amps/pedals owned or rented) | `ampcab.captures` (doing) | RT | as P1 | class E | Owner's reamp recordings (ADR-0011 capture rig) | Same pipeline as P1; waits on hardware |
| 4 | Pitch/notes estimator (vocal f0 curve, guitar notes) | vocal_glue, tuner analysis | Offline, ORT | basic-pitch class < 1 MB (to verify) | non-RT; < 0.2x real time (assumed) | Pretrained only if cleared (basic-pitch Apache-2.0 code/weights per its model card; training data to clear). Own training: synthetic from our own synth renders | Third; YIN classical stays default (ADR-0066 §1). Pretrained pitch models are fine for personal use too (§1.2) |
| 5 | Source separation (vocal/drums/bass/other) | ADR-0165 backend; tone match on full mixes | Offline, ORT | 80-300 MB (htdemucs class) | minutes per song on CPU (assumed) | Not trained by us. Pretrained weights, personal use (owner 2026-11-20, §1.2): htdemucs, Open-Unmix `umxhq`/`umxl`, a CC BY-NC drum-piece separator | **Real candidate, second group (G2)**: offline ORT in `sonora-analyze`, per-machine asset, NC label; HPSS stays the fallback with no model installed |
| 6 | Mix balance / master predictors | `ai.mix_balance`, `ai.master` (ADR-0315..0320) | Offline, ORT | MLP < 1 MB | non-RT | No licensed corpus of (stems, finished mix) pairs; synthetic only from owner sessions with consent | **Last**; classical target curves + search first; a predictor only after P2 proves the trainer |

Not a network (decided): EQ, dynamics, reverb, delay, tape/transformer/
opto/FET (physical models, ADR-0011 §3.3, explainable); loudness/true peak
(standardised); key detection (classical Krumhansl wins at our scale;
keynet stays opt-in, ADR-0066); RT pitch correction (ADR-0011 rejects ML per
block); the Claude mix assistant (an LLM over a wire, `claude.assistant`, not
a model we train or ship); timbre identification by name (never, ADR-0072).

Out of scope: video, surround, MIDI generation; training on any third-party
recording without a licence; artist/brand names in data, cards or presets.

Acceptance (plan level): ADR-0321 and ADR-0322 accepted; the G1 capture loads
in `ampcab`, passes the ESR gate of §7 and class E on the CI host's budget
test; its card validates; `planning/FINAL-ACCEPTANCE.md` has the A/B line.

## 2. Design  (visual-designer)

N/A - G1 adds a capture entry to the existing Amp capture list (name, "neural"
tag, card summary already shown by ADR-0069 UI). No new faceplate.

## 3. Contracts and integrations  (architect + plugin-engineer)

PR-A (small, first, own PR): ADR-0321 + card `training` block.
- `brain/decisions/ADR-0321-neural-model-lifecycle.md`: two paths (§1.1),
  training location, repo-vs-artifact rule, provenance, validation gates.
- Card schema (ADR-0069 card-json): optional object `training` =
  `{"pipeline": "training/<name>", "pipeline_commit": "<40 hex>",
  "config_sha256": "<64 hex>", "datasets": [{"id", "sha256", "licence",
  "source": "generated|own|cc0|cc-by|..."}], "seed": int, "framework":
  "torch==X.Y", "metric": {"name": "esr", "value": n, "test_set_sha256"}}`.
  Required when the card's `kind` is a neural capture whose `source` is
  `trained_by_sonora`; validated by `validate_card` (every refusal returned,
  never throws). `source: "third_party"` in a dataset is refused unless its
  licence is in the allow-list (CC0, CC-BY-4.0, MIT, Apache-2.0, own).
- `brain/models/TEMPLATE-model-card.md`: offline (ONNX) model card with the
  same `training` block; the ADR-0066 manifest is **not** changed (schema 1
  refuses unknown fields; provenance lives in the card the manifest points
  at, so no schema 2).
- Fake + contract test: `plugins/native/ampcab/tests/test_card_training.cpp`
  (valid block, each missing field, third-party unlicensed dataset refused).
Deliverables / paths: the ADR, `plugins/native/ampcab/src/card*.cpp|h`
(training block only), the template, the test, `brain/INDEX.md` line.
Reserved numbers: ADR-0321, ADR-0322. Protocol: none. Format: card-json
gains an optional block (backward compatible: old cards stay valid).
Acceptance: `ctest -R native_amp` passes including the new test;
`tools/pre-pr.sh` clean.

Repo vs artifact (ADR-0321, decided):
- In git: training code (`training/`), configs, lock file, cards, the
  dataset *generator* and its signal list, small weights **<= 2 MB per
  file** (every `.nam`; predictor MLPs), and parity fixtures <= 256 KB.
- Not in git: datasets (regenerable; sha256 recorded), weights > 2 MB
  (separation, pretrained ORT models): pinned release asset or upstream URL in
  the ADR-0066 manifest, fetched by the image build, sha256-checked.
- **No git-lfs**: CI checkouts, mirrors and the owner's `sonora` install pull
  plain git; lfs adds a server, a quota and a second failure mode at clone.

## 4. DAW core  (rt-engineer)

N/A - no engine, model or session change. The RT path is the existing
`NeuralModel` in `ampcab` (ADR-0111): weights are parsed and buffers sized in
`prepare`, `process` does no allocation/lock/IO; a capture over class E is
refused at load with a message (fails loudly, never degrades silently).

## 5. Plugins, DSP, host  (dsp-engineer, plugin-engineer)

G1, slices S2-S4 (one feature PR, PR-B):
- S2 `training/` pipeline (Python 3.11 + PyTorch, pinned `requirements.lock`
  with hashes), run only through `tools/train.sh` (docker image
  `training/Dockerfile`; `--gpus all` when present, CPU otherwise). It wraps
  the MIT NAM trainer's architectures so the export is a `.nam` our kernels
  read. Never part of CMake, CI's PR gate or the engine build.
- S2b dataset generator: `plugins/native/tools/neural-render` (C++, links
  `sonora_native` processors, offline): renders a fixed, seeded signal list
  (`training/signals/*.json`: sweeps, pink noise bursts, level ramps, DI-like
  plucked-string synthesis from `common/dsp`, no third-party audio) through
  a named processor and preset into 48 kHz float WAV pairs. Neutral C++,
  no platform header (ADR-0008 §1).
- S3 the model: train feather WaveNet (fallback LSTM 1x16, then nano if
  class E fails on the CI host) on `tube` at a "drive" preset; export
  `plugins/native/ampcab/captures/sonora-tube-drive.nam`, card
  `brain/models/sonora-tube-drive.md` with the `training` block, manifest
  entry (ADR-0069). CPU class E, enforced at load by the existing check.
Acceptance: ESR and class-E gates of §7 pass; capture listed and playable.

## 6. UI  (ui-engineer)

N/A - the capture list already renders manifest entries and card fields
(ADR-0069). If the "neural" tag is not shown today, it is a BACKLOG
follow-up, not part of G1.

## 7. Tests  (tester)

- Kernel equivalence (exists, ADR-0011 table): `common/dsp/neural` vs the NAM
  reference <= 1e-5 on the shipped capture; extend `test_neural` to load
  `sonora-tube-drive.nam`. Label `dsp`.
- Export parity: `training/tests/test_export.py` (run by `tools/train.sh
  --test`, not CI): PyTorch output vs our C++ kernel output (via
  `neural-render --model`) on the committed 2 s fixture, max abs diff <= 1e-5.
- Learned-vs-truth (synthetic ground truth, no ear needed):
  `native_neural_selfcapture` renders the held-out signal set through
  `tube` (truth) and the capture; ESR <= 0.01 (G1 target; 0.02 hard fail),
  third-octave level diff <= 1 dB 80 Hz-8 kHz, THD at -12/-6/0 dBFS 1 kHz
  within 1 dB of truth. Fixture is the seeded generator, not a WAV.
- Golden regression: capture output sha-free tolerance test (1e-6) against a
  committed 0.5 s golden (<= 96 KB) so a kernel change is caught.
- Class E: existing `native_amp` budget test covers the new capture
  (load-independent relaxed budget as in #756).
- Card: contract test of PR-A; `check_capture_file` sha256 on the new file.
- Offline models (later groups): ORT output vs PyTorch on a fixture within
  1e-4; predictor judged on synthetic targets with known params (param error
  and ADR-0309 feature residual within tolerance) and on evaluations saved
  (>= 30% fewer CMA-ES evaluations to the same residual).
Labels: `dsp`, `native`. New targets named `native_*`, reachable from
`sonora_portable`. Suite < 60 s Release with `SONORA_DSP_QUICK=1`.
`tools/local-ci.sh --dry-run`: to be pasted by the tester in PR-B.

## 8. QA  (tester)

- Load the capture in `ampcab` at 44.1 and 48 kHz (resampling path), check
  no refusal and no xrun on a 128 quantum.
- A/B with `tube` at the training preset: levels matched, no clicks on
  bypass, CPU meter shows class E.
- Remove the `.nam` file: capture disabled with the card message, no crash,
  no fallback to another capture.
- Owner listening -> `planning/FINAL-ACCEPTANCE.md` line "neural tube drive
  vs physical tube, A/B" (owner ear; not a gate for the PR).

## 9. Quality checks

ASan/TSan nightly; RTSan on `ampcab` process path (micro-build); rt-safety
audit not required for PR-A (no RT change), required for PR-B only if the
kernel is touched. Class E reported with the host's load. Files < 500
lines (Python included). Code review focus: provenance (no third-party
audio, dataset sha256 in card), determinism of the generator (seeded),
export format. Docs: ADR-0321/0322, `brain/models/sonora-tube-drive.md`,
`training/README.md`.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md` (own names only). Python:
`ruff` + `pytest` inside the training container; no notebook committed.

## 11. Dependencies and order

contract PR-A -> S2, S2b in parallel -> S3 -> S4 -> integrator -> PR-B.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S1 contract: ADR-0321 + card `training` block + test | plugin-engineer | M | high (contract, take provenance policy) | opus | feat/neural-contract | main | ADR-0321, ampcab card src, template, test |
| S2 training pipeline + container | dsp-engineer | M | med (a tool) | sonnet | feat/neural-train | PR-A branch | `training/`, `tools/train.sh` |
| S2b `neural-render` generator | dsp-engineer | M | med (one tool) | sonnet | feat/neural-render | PR-A branch | `plugins/native/tools/neural-render*`, `training/signals/` |
| S3 train + ship tube-drive capture, ADR-0322, card | dsp-engineer | M | med (one plugin) | sonnet | feat/neural-tube | S2+S2b | capture, card, manifest, ADR-0322 |
| S4 tests of §7 + QA | tester | M | med | sonnet | feat/neural-tests | S3 | `plugins/native/ampcab/tests`, `common/dsp/tests` |

Integrator: dsp-engineer of S3. Single PR titles: PR-A "contracts: neural
model lifecycle and card training block (ADR-0321)"; PR-B "ai: first trained
neural model - tube drive self-capture end to end (ai.neural_models,
ADR-0322)".

Following groups (one feature PR each, in this order):
1. **G2 separation backend** (moved up from G5, owner 2026-11-20, §1.2):
   an ONNX Runtime `StemSeparator` backend (ADR-0165) in `sonora-analyze`
   for htdemucs / Open-Unmix, vocal/drums/bass/other, offline, per-machine
   weights through the ADR-0066 manifest with the NC label; HPSS is used when
   no model is installed. It needs no training, only the ORT path ADR-0066
   already decides, so it can start right after G1's contract (PR-A) and in
   parallel with PR-B. A drum-piece (kick/snare/hat) separator is a second
   slice of this group, behind the open question of how to run it without
   its unlicensed code (§1.2 rule 4).
2. **G3 predictor** `ai.tone_match_predictor` (ADR-0310, generalised to
   guitar/drums/vocal heads): starts when ai.tone_match_plugin's render
   engine (ADR-0309 method b) is on main; reuses `training/` and adds the
   ORT parity test. Pleno slices, contract S high/opus.
3. **G4 owner captures** (`ampcab.captures`): same pipeline, waits on
   hardware.
4. **G5 pitch/notes** offline model: personal use allowed (§1.2); the researcher still confirms the model card.
5. (G5 in the old numbering, separation, is now G2.)
6. **G6 mix/master predictors**: after G3 shows the trainer pays off.

Reorder requested in the other plans (lead/architect to apply when they land):
- ai.tone_match_drums, ai.vocal_glue, ai.tone_match_plugin: ML isolation
  (G2) becomes the preferred isolation when a model is installed; HPSS is
  the fallback. Applied in those plans (2026-11-20 amendment).
- ai.tone_match_plugin: expose the method-b render engine as a batch API
  (`render(settings[], clip) -> features[]`) the generator can call; the
  predictor (ADR-0310) moves from "later follow-up" to the next group.
- ai.tone_match_drums, ai.vocal_glue: their predictor follow-ups become heads
  of the one ADR-0310 trainer, not separate trainers/ADRs.
- ai.mix_balance, ai.master: classical first; neural predictor only as G6.
- claude.assistant: unchanged (no trained model).

## 12. Risks and open questions

| Question / risk | Recommended default |
|---|---|
| Feather misses class E on a quiet machine with the IR (ampcab.budget rerun still open) | Ship LSTM 1x16 or nano; the existing load check refuses rather than glitches. Researcher: run `ampcab-budget` quiet rerun |
| Owner has no CUDA GPU | CPU training: feather on 10 min audio is assumed hours, not days; predictor MLP minutes. Researcher measures one epoch on the owner's host |
| A self-capture "only copies our own plugin" | Accepted: it proves the whole pipeline with known truth and gives a cheaper-CPU variant; real value comes with G3 hardware captures |
| GPU nondeterminism breaks reproducibility | Reproducible = same data sha + config + seed give a model passing the same gates; shipped weights are pinned by sha256, never re-trained in CI |
| Predictor quality vs synthetic data | Gate on evaluations saved; a predictor that saves < 30% is not shipped, search alone stays |
| Separation weights non-commercial / disputed (htdemucs) | Allowed for the owner's personal use (§1.2): per-machine asset, never in git or a public image; HPSS stays the fallback |
| **RISK: NC weights if Sonora is ever distributed or sold** | Trigger: the owner (or anyone) distributes the image or the source with models, sells Sonora, offers it as a service, or hands a build to another person. Before that: remove every `non_commercial` manifest entry and its card from the image build, run the audit command of §1.2, replace each with a `cleared` model or HPSS/classical. Features that depended on an NC model fall back, they do not disappear silently (the UI says which). The owner decides; the architect re-opens this plan at that point |
| Pretrained offline models with uncleared training data (basic-pitch, beat-this precedent) | `weights_status: conditional`, off unless `allow_conditional_models` (ADR-0066) |
| ORT image size and version | Already decided: Debian `libonnxruntime-dev` 1.21, only `sonora-analyze` (ADR-0066). No own offline engine: it would duplicate ORT for no gain |
| Training stack drift (PyTorch versions) | Pinned lock with hashes; container image digest recorded in the card |

## 13. Done =
- [ ] contract PR-A merged (ADR-0321, card training block, test)
- [ ] S2, S2b, S3, S4 merged into the feature branch by the integrator
- [ ] tests of §7 pass (commands and output in PR-B)
- [ ] QA scenarios of §8 done; FINAL-ACCEPTANCE line added
- [ ] quality checks of §9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
