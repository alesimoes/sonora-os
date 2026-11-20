# ADR-0321: Neural model lifecycle - training, provenance, artifacts, validation

Status: Accepted (contract; dsp-engineer, 2026-11-20, from the approved plan
`planning/plans/ai.neural_models.md`, architect sign-off 2026-11-20).

Builds on: ADR-0011 §3.3 (neural captures only for the amp/cab family), §4.2
(two inference tiers), §4.6 (training data and captures: ours or licensed,
unclear means excluded), §5 (names); ADR-0004 (no black-box cloning);
ADR-0066 (ONNX Runtime only in `sonora-analyze`, the models manifest);
ADR-0069 (capture cards, card-json); ADR-0111 (`NeuralModel`, LSTM kernel);
ADR-0152 (class E). Research: `brain/research/2026-11-20-neural-models-for-plugins.md`,
`brain/research/2026-11-20-open-models-licences.md`.

## Summary

Every network Sonora trains follows one reproducible path and records it on
its card. There are **two inference paths, never a third**: real time through
the fixed kernels of `common/dsp/neural` (`.nam`, amp/drive family only) and
offline through ONNX Runtime inside `sonora-analyze` (`.onnx`). The card-json
of ADR-0069 gains an optional `training` block (pipeline and its commit,
config hash, datasets with hash, licence and source, seed, framework, the
held-out metric, the weights' licence and who may use them); it is required
when a capture's new `source` value `trained_by_sonora` is set, parsed by
`parse_card`, policed by `validate_card`, written back by `format_card`.
Third-party training data passes only with a licence on an allow-list;
non-commercial data or weights are allowed for the owner's own machine only,
must carry `use: personal_non_commercial`, and are refused by the build check
of anything that ships (`check_shippable`): NC weights are never committed.
In git: training code, configs, cards, the dataset generator and weights of
at most 2 MB per file; not in git: datasets and larger weights. No git-lfs.
No protocol, session-format or models-manifest schema change.

## Context

The owner asked for neural models in the plugins (2026-11-20). ADR-0011
allows real-time networks only in `common/dsp/neural` and only for the
amp/cab family; ADR-0066 already loads offline models by sha256 from a
manifest. What was missing is how a model we train ourselves is made,
recorded and checked, so the first model (ADR-0322, a self-capture of our
own tube stage) and every later one can be rebuilt and audited. On the same
day the owner ruled that non-commercial weights and datasets may be used on
his own machine (plan §1.2), which needs a label and a rule that keeps them
out of git and out of any distributed image.

## Decision

1. **Two paths.** Real time: `common/dsp/neural` kernels (WaveNet, LSTM),
   sized at `prepare`, enforced against class E at load (ADR-0111, ADR-0152).
   Offline: ONNX Runtime in `sonora-analyze` only (ADR-0066 §2). A per-block
   general runtime stays forbidden (ADR-0011 §4.2).
2. **Training location.** Code under `training/` (Python, pinned lock file
   with hashes), run only through `tools/train.sh` in its container; never in
   CMake, the PR gate or the engine build. Datasets come from a seeded
   generator in the tree (`plugins/native/tools/neural-render`) or from
   licensed sources recorded on the card.
3. **The `training` block** (card-json, ADR-0069), optional on any capture
   card, refused on an `ir` card, required when `source` is
   `trained_by_sonora` (a network trained on renders of our own processor;
   `unit.type` names that processor and `unit.serial` its version):

   ```json
   "training": {
     "pipeline": "training/<name>",
     "pipeline_commit": "<40 lower hex: the trainer's version>",
     "config_sha256": "<64 lower hex>",
     "datasets": [{"id": "...", "sha256": "<64 lower hex>",
                   "licence": "own|CC0-1.0|CC-BY-4.0|...",
                   "source": "generated|own|third_party"}],
     "seed": 20261120,
     "framework": "torch==X.Y.Z",
     "metric": {"name": "esr", "value": 0.008, "test_set_sha256": "<64 lower hex>"},
     "weights_licence": "GPL-3.0-or-later",
     "use": "distributable|personal_non_commercial"
   }
   ```

   Every field is required inside the block; unknown keys are refused, as in
   the rest of the card. `parse_card` refuses shape (missing, mistyped,
   unknown, bad enum); `validate_card` refuses policy and lists every refusal,
   never throws. `parse_card(format_card(c)) == c`. Old cards without the
   block stay valid.
4. **Data licence policy.** `generated` and `own` data carry the licence
   `own`. `third_party` data passes for distributable weights only with a
   licence on the allow-list `CC0-1.0`, `CC-BY-4.0`, `MIT`, `Apache-2.0`.
   The non-commercial list (`CC-BY-NC-4.0`, `CC-BY-NC-SA-4.0`,
   `CC-BY-NC-ND-4.0`, `research-only`) passes only with
   `use: personal_non_commercial`; a non-commercial `weights_licence` needs
   the same label. Anything else is refused: unclear means excluded.
5. **Non-commercial weights never ship.** A `personal_non_commercial` model is
   a per-machine asset: never committed to git, never fetched by the build of
   a public or distributed image, never uploaded. Its card may live in
   `brain/models/`; `check_shippable` refuses it in the capture manifest and
   `ampcab-card-check` runs it on every manifest entry. Every report or UI
   where such a model took part shows the label "NC model" and its name
   (plan §1.2 rule 2; implemented with the first NC model).
6. **Repo vs artifact.** In git: `training/`, configs, lock file, cards, the
   dataset generator and its signal list, weights of at most 2 MB per file
   (every `.nam`, predictor MLPs) and parity fixtures of at most 256 KB. Not
   in git: datasets (regenerable, sha256 on the card) and weights over 2 MB
   (a pinned release asset or upstream URL in the ADR-0066 manifest, fetched
   by the image build, sha256-checked). No git-lfs.
7. **Validation gates** (per model, in its own ADR): kernel equivalence to
   the reference implementation within 1e-5, export parity PyTorch vs our
   kernel within 1e-5 (offline: ORT vs PyTorch within 1e-4), the held-out
   metric on the card, class E for real time, a golden regression. A model
   is reproducible when the same data hashes, config and seed give a model
   that passes the same gates; shipped weights are pinned by sha256 and never
   retrained in CI.
8. **Offline model cards** use `brain/models/TEMPLATE-model-card.md` with the
   same `training` block. The ADR-0066 manifest is not changed: schema 1
   refuses unknown fields, and provenance lives in the card the manifest
   points at.

### Proposed amendment to ADR-0066 (not applied here)

The plan's §1.2 proposal, recorded for the first NC offline model's PR
(G2, separation) and not part of this contract: add `non_commercial` to
`weights_status`, with a mandatory `licence` text, loaded only when the
operator config sets `allow_non_commercial_models` (a second switch, default
false, separate from `allow_conditional_models` so "uncertain" and "known
NC, owner accepted" stay distinct); a result field
`non_commercial_models_used: [names]` that drives the "NC model" label; and
an audit command `sonora-analyze models --licences` listing every manifest
entry that is not `cleared`. Recommended form: a documented extension of the
schema-1 enum (old manifests stay valid, an old loader refuses the new value
loudly), decided by that PR.

## Rationale

- Provenance on the card, not in the manifest, keeps one record per model and
  avoids a manifest schema 2 for data the loader never reads.
- A licence allow-list rather than a deny-list follows ADR-0011 §4.6:
  unclear means excluded.
- A separate `use` label rather than inferring "NC" from licence strings
  makes the owner's acceptance explicit and lets the build check refuse on
  one field.

## Consequences

- `sonora::ampcab::CaptureCard` gains `Training training` and
  `CaptureSource::trained_by_sonora`; `card_training.h` holds the types,
  `is_permissive_data_licence`, `is_non_commercial_licence`, `check_shippable`.
- Test: `native_ampcab_card_training` (round trip, every required field,
  unlicensed third-party data, NC label, NC never ships).
- ADR-0322 (first model) is the first card with the block.

## Alternatives rejected

- **Provenance in the manifest (schema 2).** Two records drift; the loader
  does not need it.
- **git-lfs for weights.** A server, a quota and a second failure mode at
  clone for CI, mirrors and the owner's install.
- **A third inference path** (a general runtime per block). Forbidden by
  ADR-0011 §4.2.
