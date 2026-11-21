# Model card: TEMPLATE (non-commercial separation model, per machine)

Copy to `brain/models/<name>.md` when the owner installs a separation model
whose weights are non-commercial (ADR-0328, plan `ai.neural_models` section
1.2). The card is in git; **the weights and the manifest entry are not**: the
entry goes in the machine's local manifest (`--local-manifest` or
`SONORA_MODELS_LOCAL_MANIFEST`), never in
`plugins/native/models/manifest.json`.

The card must contain, exactly, the line

    Use: personal / non-commercial use

because the loader refuses a `non_commercial` model whose card lacks the text
`personal / non-commercial use`. Reports and the UI then show "NC model" and the
model's name.

Fill in, from the project's own files (what the author states, not what we
assume):

- Upstream: repository and release URL, commit or release tag.
- Code licence and weights licence, separately, with where each was read. A code
  repository with no licence file is **all rights reserved**: do not read or
  port it; use only an ONNX file obtained without its code, or an external tool.
- Training data and its licence.
- ONNX file: how it was obtained (a published export, or our own export from
  the paper's architecture), opset, size, sha256.
- Layout: only `waveform_stems_v1` runs today (input `[1, 2, N]` planar float32,
  output `[S, 2, N]` or `[1, S, 2, N]`); say if the file does not match.
- Stem names in output order, the chunk length `segment_samples`, sample rate.
- Not determined.

Local manifest entry (example; `sha256` and `size_bytes` are those of the file on
this machine, `stems` are lower-case `[a-z0-9_-]+`):

```json
{
  "schema": 1,
  "models": [
    {
      "name": "<name>",
      "version": "<release or commit>",
      "file": "<file>.onnx",
      "url": "https://<pinned upstream asset>",
      "sha256": "<64 lower-case hex>",
      "size_bytes": 0,
      "licence": "<SPDX id of the weights, e.g. CC-BY-NC-4.0>",
      "licence_url": "https://<the licence text>",
      "weights_status": "non_commercial",
      "training_data_note": "<the licence statement and the data's licence>",
      "card": "brain/models/<name>.md",
      "onnx_opset": 17,
      "input": { "sample_rate": 44100, "channels": 2, "layout": "waveform_stems_v1" },
      "outputs": ["<output tensor name>"],
      "ort_min_api": 21,
      "attribution": "<text for the third-party notices>",
      "stems": ["vocals", "drums", "bass", "other"],
      "segment_samples": 0
    }
  ]
}
```

Run: `sonora-analyze separate song.wav --out-dir DIR --local-manifest M
--models-dir D --allow-non-commercial-models`. Audit before any distribution:
`sonora-analyze models --licences --distributable`.
