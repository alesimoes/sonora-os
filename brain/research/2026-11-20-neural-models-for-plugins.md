# Neural models for the plugins: what is known, what is assumed (2026-11-20)

For plan `planning/plans/ai.neural_models.md` (ADR-0321/0322 reserved).

## Verified (in the repo or a primary source)

- Real-time neural inference is allowed only for the amp/cab family and only
  through `common/dsp/neural` (ADR-0011 §3.3, §4.2); general runtimes per
  block are refused. WaveNet and LSTM kernels exist with a 1e-5 bar against
  the NAM MIT reference (ADR-0111).
- Class E is p99.9 <= 250 us, max <= 500 us for one capture plus a 200 ms IR
  (ADR-0152). Loaded-host measurement, networks alone, q128 48 kHz
  (`brain/research/native-ampcab-n3.md`): nano 842 w 59/162/247 us; feather
  3 026 w 155/353/418 us generic, 89 us p50 AVX2; standard 13 802 w misses
  on generic kernels.
- ONNX Runtime is linked only by `sonora-analyze`, Debian `libonnxruntime-dev`
  1.21, behind `SONORA_WITH_ONNX`; models pinned by sha256 in
  `plugins/native/models/manifest.json`, never downloaded (ADR-0066).
- Spotify basic-pitch: code and model card Apache-2.0
  ([GitHub](https://github.com/spotify/basic-pitch),
  [model card](https://huggingface.co/spotify/basic-pitch)).
- NAM trainer recommends a CUDA GPU; CPU training is much slower
  ([docs](https://neural-amp-modeler.readthedocs.io/en/latest/tutorials/full.html),
  [repo](https://www.github.com/sdatkinson/neural-amp-modeler)).

## Disputed / not cleared

- htdemucs weights: tagged MIT on a Hugging Face upload, but an open
  discussion questions it, and other sources say CC BY-NC 4.0 and training
  on MUSDB18-HQ plus proprietary data
  ([discussion](https://huggingface.co/adefossez/HTDemucs/discussions/1),
  [model](https://huggingface.co/adefossez/HTDemucs)). Treat as not cleared.
- basic-pitch training data licence: not checked.

## Assumed (measurement handed to the researcher)

| Assumption | Measurement that settles it |
|---|---|
| Feather + 200 ms IR fits class E on a quiet machine | `ampcab-budget` quiet rerun (ampcab.budget open part) |
| Feather training on ~10 min audio takes hours on the owner's CPU | One epoch timed in `tools/train.sh` on the owner's host; note GPU presence |
| Predictor MLP inference < 20 ms per query via ORT | Time `sonora-analyze` with a 300 k-param MLP, 100 runs, p99 |
| ESR <= 0.01 is reachable against our own `tube` at a drive preset | First training run's held-out ESR |
| A predictor warm start saves >= 30% CMA-ES evaluations | A/B on the synthetic target set of ADR-0309 |
