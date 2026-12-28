# A published separator ONNX export for `waveform_stems_v1` (S1 of AS Drum Trigger)

2026-12-27. Desk research and code reading. **No model was downloaded or run.**
Implementation read: `plugins/analyze/src/separation/model_backend.cpp`,
`plugins/analyze/src/models/`.

## Result

The StemSplit exports of HT-Demucs fit the adapter as it is. **No layout or code
change**: the STFT is inside the graph. What is needed is a per-machine local
manifest entry and card (below). Unverified until someone runs it.

Sources: model cards
[4-stem](https://huggingface.co/StemSplitio/htdemucs-onnx) and
[6-stem](https://huggingface.co/StemSplitio/htdemucs-6s-onnx); file sizes and
SHA-256 from `https://huggingface.co/api/models/StemSplitio/<repo>?blobs=true`;
tensor names from the 4-stem `infer.py` in the same repo.

| | 4-stem | 6-stem |
|---|---|---|
| Input `mix` | float32 [1, 2, 343980], 44.1 kHz | same |
| Output `stems` | [1, 4, 2, 343980] | [1, 6, 2, 343980] |
| Stem order | drums, bass, other, vocals | drums, bass, other, vocals, guitar, piano |
| fp32 file, bytes | 316 446 953 (`htdemucs.onnx`) | 258 159 781 (`htdemucs_6s.onnx`) |
| fp16-weights file, bytes | 165 612 636 | 136 428 532 |
| opset | 17 | 17 (card gives 17 for fp32) |

For drum kit extraction the 4-stem is enough.

## Against our adapter

| Point | Adapter | Export / upstream | Effect |
|---|---|---|---|
| Shape, output | [1,2,N] to [S,2,N] or [1,S,2,N] | [1,S,2,N] | fits |
| N | `segment_samples`, else 10 s (441000) | fixed 343980 | **manifest must set 343980** |
| Overlap | 10 %, linear | `infer.py`: 25 %, linear fades | chunk-edge quality unverified |
| Normalisation | none | `infer.py` none; upstream `api.py` normalises the whole song by mean/std | see below |
| Size bound | 25 MB, or 1024 MB if `non_commercial` | 166-316 MB | only loads as `non_commercial` |
| ONNX Runtime | system library | opset 17; this machine has 1.23.2 | expected to load, not tried |

Normalisation: `HTDemucs.forward` already normalises both branches per chunk and
undoes it on the output
([htdemucs.py](https://github.com/adefossez/demucs/blob/main/demucs/htdemucs.py),
forward), so the outer step of
[api.py](https://github.com/adefossez/demucs/blob/main/demucs/api.py) should
change next to nothing. That is an inference from the source, not a measurement.

Other published exports take a spectrogram as a second input and put the STFT
outside the graph (e.g. [kickvn/htdemucs-onnx](https://huggingface.co/kickvn/htdemucs-onnx),
from a search summary, card not read). Not needed. No Open-Unmix or Spleeter
export was looked for in this pass.

## Licence

- The export repos are tagged MIT.
- The upstream author says otherwise for the weights: "The license of the weights
  is not clear", and for the 6-stem model "likely means CC-NC-BY"
  ([adefossez/demucs README, License](https://github.com/adefossez/demucs#license)).
  A repackager's MIT tag does not settle that.
- So: `weights_status: non_commercial`, per machine, user's own download, never in
  git or the image, never fetched by Sonora (ADR-0328).
- The drum-piece splitter (MDX23C DrumSep) has no licence and does not ship.

## Time and memory

- Card, Apple M4 Pro CPU, one 7.8 s segment: about 1.6 s and 1.1 GB RAM, both
  models. A third party's figure, not ours.
- Arithmetic for a 214 s song: 31 chunks with our 10 % overlap; adapter buffers
  about 0.8 GB (4 stems) on top of the model. Not measured.
- Our runner uses 2 intra-op threads (`runner_ort.cpp`), so wall time here may be
  far from the card's. **No x86 figure exists.** The 1:36 / 6.3 GB in the plan is
  from another runtime and does not carry over.
- There is no low-memory check before a run. A large file on a small machine can
  be killed by the OS rather than "say so and stop" (plan 5.2). Open.

## To run it on one machine

Put the model in `DIR`, then `DIR/local.json`:

```json
{"schema": 1, "models": [{
  "name": "htdemucs", "version": "d54ed9eb",
  "file": "htdemucs.onnx",
  "url": "https://huggingface.co/StemSplitio/htdemucs-onnx/resolve/d54ed9eb60e258ea82131c6ee14578628816456a/htdemucs.onnx",
  "sha256": "68d0bf16428ef66e692cdff8a9ccf28f1ef3f69440d57e58605a4cc55fcc5e74",
  "size_bytes": 316446953,
  "licence": "weights licence unclear (upstream author)",
  "licence_url": "https://github.com/adefossez/demucs#license",
  "weights_status": "non_commercial",
  "training_data_note": "MusDB HQ and extra songs; upstream: licence not clear",
  "card": "htdemucs.md", "onnx_opset": 17, "ort_min_api": 17,
  "input": {"sample_rate": 44100, "channels": 2, "layout": "waveform_stems_v1"},
  "outputs": ["stems"],
  "attribution": "HT-Demucs, Meta; ONNX export by StemSplit",
  "stems": ["drums", "bass", "other", "vocals"], "segment_samples": 343980
}]}
```

`DIR/htdemucs.md` must contain the line `personal / non-commercial use`.

    sonora-analyze separate song.wav --out-dir OUT --method model --model htdemucs \
        --local-manifest DIR/local.json --models-dir DIR --cards-root DIR \
        --allow-non-commercial-models

The manifest above has not been parsed or run here.

## Open

1. Does the graph load and run in ONNX Runtime 1.23.2, and give the right stems?
2. Wall time and peak RSS for a whole song on our x86 machines.
3. Chunk edges with 10 % against 25 % overlap.
4. Plan 5.2 and section 0 cite
   `brain/research/2026-12-16-stem-separation-state-of-the-art.md`; it is in no
   commit this clone knows.
