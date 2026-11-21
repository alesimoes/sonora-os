# ADR-0328: Offline source separation in sonora-analyze, and non-commercial weights in the manifest

Status: Accepted (plan `ai.neural_models` group G2, 2026-11-20; amends ADR-0066
§3 as the plan's §1.2 and ADR-0321 §"proposed amendment" asked).

Builds on: ADR-0004, ADR-0011 §3.4/§4.1/§4.6, ADR-0066 (manifest, loader, ORT
only in `sonora-analyze`), ADR-0165 (StemSeparator, HPSS baseline), ADR-0321
(neural lifecycle, NC rules), owner decision 2026-11-20 (personal,
non-commercial use of NC weights). Research:
`brain/research/2026-11-20-open-models-licences.md`,
`brain/research/2026-11-15-stem-split-backend.md`.

## Summary

`sonora-analyze separate <wav> --out-dir DIR` splits a stereo or mono file into
stem WAVs, offline. When a separation model is installed on this machine, and
its manifest entry, digest and weights status pass, it runs through ONNX
Runtime; otherwise the classical HPSS of `common/stems` runs. **The path used
is always in the report** (`path`: `model` or `hpss`), with the model, its
sha256 and licence state, the label **"NC model"** and
`non_commercial_models_used` when non-commercial weights took part, and the
`fallback_reason` when `auto` chose HPSS. A model the operator asked for
(`--method model`, `--model NAME`) that cannot run is exit 1, never a quiet
HPSS. The ADR-0066 manifest gains the `weights_status` value `non_commercial`
and two optional fields (`stems`, `segment_samples`); the operator config gains
the second switch `allow_non_commercial_models` (default false); and
`sonora-analyze models --licences` audits every entry that is not `cleared`.
No weights are in git. No protocol or session-format change.

## Decision

### 1. `non_commercial` in the manifest (amends ADR-0066 §3)

- `weights_status` is `cleared`, `conditional` or `non_commercial`.
  `conditional` still means "uncertain"; `non_commercial` means "the licence is
  known to forbid commercial use and the owner accepted that for their own
  machine". The two stay distinct.
- A `non_commercial` entry needs a non-empty `training_data_note` (it carries the
  licence statement) and its `licence`/`licence_url` as before. Its card
  (`brain/models/<name>.md`) must contain the exact text
  `personal / non-commercial use`; the loader refuses the model without it.
- `verify_file` refuses a `non_commercial` model unless
  `ModelPolicy::allow_non_commercial_models` (`--allow-non-commercial-models`,
  passed by engine/control from the setting; default false). The conditional
  switch does not open it.
- Schema stays 1: the new enum value and the two optional fields are a
  documented extension (ADR-0066 §3 already says a field change amends the ADR
  and `model_manifest.h` together). Optional `stems` (unique `[a-z0-9_-]+`
  names, the model's output stems in order) and `segment_samples` (the fixed
  chunk length the graph takes; only with `stems`).
- **NC entries are per machine.** The repository manifest holds no
  `non_commercial` entry (a test fails if one appears). The entry lives in a
  second manifest on the machine, given by `--local-manifest` or
  `SONORA_MODELS_LOCAL_MANIFEST`, merged after the repository one; a name in
  both is refused so a local entry cannot shadow a cleared one.
- Size bounds (ADR-0011 §4.6): a `non_commercial` file may weigh up to 1 000 MB
  (a separation model is 100-300 MB), and does not count in the 100 MB image
  total, because it is never in the image. Cleared and conditional bounds are
  unchanged.

### 2. Which path runs

| Case | `auto` (default) | `--method model` / `--model NAME` | `--method hpss` |
|---|---|---|---|
| no separation model in the manifest | hpss, reason stated | error | hpss |
| policy switch off for its status | hpss, reason names the switch | error naming the switch | hpss |
| built without ONNX Runtime | hpss, reason stated | error | hpss |
| file not installed on this machine | hpss, reason stated | error | hpss |
| installed, digest/size mismatch, card missing or unlabelled, load failure | **error** | error | hpss |
| installed and valid | model | model | hpss |

"Installed but wrong" is an error in every mode: a corrupt file is not "no
model", and the operator must not read a result from a path they did not ask for
(ADR-0066 §1). The fallback exists only for "nothing usable to run", and then
the report and stderr say so. `auto` picks the first manifest entry whose stems
include `vocals` (a full-mix separator); a drum-piece model is chosen by name.

### 3. The model adapter (layout `waveform_stems_v1`)

The adapter runs a graph with input `[1, 2, N]` planar float32 at the manifest's
`input.sample_rate` and output `[S, 2, N]` or `[1, S, 2, N]`, S = `stems.size()`.
It does what the graph should not know: rate conversion to and from the file's
rate on the common/dsp polyphase pair (exact latency, compensated), mono
duplicated to stereo, fixed-length chunks (`segment_samples`, else 10 s) with a
10 % linear cross-fade, zero-padded last chunk, and a finite-output check.
Cancel is polled between chunks. It is the only layout; a model needing another
(an STFT outside the graph, two inputs) is a new layout in a later slice, with
its own test against a real export. Memory is the whole file at the model rate
plus the stems (about 340 MB for four stems of a 4-minute stereo file);
streaming by chunk is a follow-up.

What this ADR does **not** claim: that stock htdemucs or any drum-piece model
runs through it. A published htdemucs ONNX export takes a waveform and a
spectrogram (STFT in the host) and returns two tensors; that needs its own
layout and a file to validate against. The slice proves the path end to end on a
tiny hand-encoded ONNX graph in the tests, not on a real separator.

### 4. Report

`{"pass":"separate","path":"model|hpss","model":{name,version,sha256,licence,
weights_status,card}|null,"non_commercial_models_used":[names],"label":"NC
model"|null,"fallback_reason":string|null,"sample_rate","channels",
"duration_s","stems":[{"name","file"}]}`. Stems are new files
`<input stem>.<name>.wav` (float32); an existing file is never overwritten and a
failed run removes what it created. Exit codes as ADR-0046.

### 5. `models --licences`

Lists every entry whose weights are not `cleared`: name, status, licence,
licence URL, note, card, and whether the file is installed. `non_commercial_count`
and `distributable` (true when there is no `non_commercial` entry) give the
audit of the plan's risk row; `--distributable` exits 1 when one is present, so
the image build or a release script can refuse. Manifest location:
`--manifest`, `SONORA_MODELS_MANIFEST`, else beside the binary
(`data/models/manifest.json` in the build tree,
`../share/sonora/analyze/models/` installed); model files `--models-dir`,
`SONORA_MODELS_DIR`, else the manifest's folder; cards `--cards-root`,
`SONORA_CARDS_ROOT`, else three folders above a manifest in
`plugins/native/models/`.

### 6. Provenance and code licences

No weights are downloaded, committed or fetched by this change. Code with no
licence (the drum-piece separator's repository) is not read or ported; a model
from it enters only as an ONNX file obtained without its code (a published
export, or one we make from the paper's architecture), or runs as an external
tool outside the tree. `common/stems`' own `OnnxSeparator` (ADR-0284, spectral
masks, licence allow-list that refuses NC) is untouched; this path is the one
that serves personal NC weights, and a later slice may unify them.

## Consequences

- The classical separation is always there; a model upgrades it only when the
  owner installed one and switched the NC permission on, and the result says so.
- Distributing the image or source (plan risk "NC weights") starts with
  `sonora-analyze models --licences --distributable` and the removal of every
  local NC entry; features fall back to HPSS and the UI says which.
- engine/control must pass `allow_non_commercial_models` and show the label
  (UI work, not in this change).

## Unverified

- The adapter has been run against a fake runner and a hand-encoded gain graph
  only, never a real separation model; a real model's chunk-edge behaviour,
  speed and memory are not measured.
- Whether any published ONNX export of the models named in the research note
  fits `waveform_stems_v1`.
