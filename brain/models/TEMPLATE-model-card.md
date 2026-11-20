# Model card: TEMPLATE (offline ONNX model we trained; copy to `brain/models/<id>.md`)

For an offline model run by `sonora-analyze` (ADR-0066) that Sonora trained
(ADR-0321). Real-time amp captures use `TEMPLATE-capture-card.md` instead,
with the same `training` block. The card exists before the weights enter
`plugins/native/models/manifest.json`; the manifest entry points here and is
not extended (ADR-0321 §8).

Prose: what the model predicts, its input and output tensors, the gates it
passed (ORT vs PyTorch parity within 1e-4, the held-out metric), what is not
determined. No brand, artist or model-number names (ADR-0011 §5).

Licence rules (ADR-0321 §4, §5): `generated`/`own` data has licence `own`;
`third_party` data needs `CC0-1.0`, `CC-BY-4.0`, `MIT` or `Apache-2.0`; a
non-commercial licence (`CC-BY-NC-*`, `research-only`) is allowed only with
`"use": "personal_non_commercial"`, and then the weights are a per-machine
asset: never committed, never in a distributed image, labelled "NC model"
wherever they take part.

Training block (every field required; unknown keys refused):

```json
"training": {
  "pipeline": "training/<name>",
  "pipeline_commit": "<40 lower-case hex>",
  "config_sha256": "<64 lower-case hex>",
  "datasets": [
    {"id": "<dataset id>", "sha256": "<64 lower-case hex>",
     "licence": "own", "source": "generated"}
  ],
  "seed": 0,
  "framework": "torch==X.Y.Z",
  "metric": {"name": "<metric>", "value": 0.0, "test_set_sha256": "<64 lower-case hex>"},
  "weights_licence": "GPL-3.0-or-later",
  "use": "distributable"
}
```

- Manifest entry: id, file, size, sha256, `weights_status` (ADR-0066).
- Input / output: placeholder.
- Gates passed, with commands and figures: placeholder.
