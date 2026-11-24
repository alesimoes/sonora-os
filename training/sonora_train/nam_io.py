# SPDX-License-Identifier: GPL-3.0-or-later
"""Write and read the `.nam` file our C++ reader accepts.

Format 0.5.4 (the NAM project's open JSON format): {"version", "metadata",
"architecture": "LSTM", "config": {"num_layers", "input_size": 1,
"hidden_size"}, "weights": [...], "sample_rate"}. What the reader takes is
exactly what common/dsp/neural runs (plugins/native/ampcab/include/sonora/
ampcab/nam_file.h); anything else it refuses by name.

Weights are written as float32's shortest round-trip text, so reading the
file back gives the same float32 numbers the trainer held, in few bytes.
"""
import json

import numpy as np

from .model import NamLstm, flatten_weights, load_flat

NAM_VERSION = "0.5.4"
MAX_BYTES = 2 * 1024 * 1024  # ADR-0321 §6: weights in git are at most 2 MB per file


def export_nam(model, path, rate, name, loudness_db=None, note="", version=NAM_VERSION, training=None):
    """Writes the file; `version` is any 0.5.x or 0.6.x (the reader's range), `training` an optional metadata block."""
    if not (version.startswith("0.5.") or version.startswith("0.6.")):
        raise ValueError(f"the reader takes format 0.5.x or 0.6.x, not {version!r}")
    meta = {"name": name, "modeled_by": "Sonora training pipeline (ADR-0321)", "gear_type": "amp"}
    if training:
        meta["training"] = training
    if note:
        meta["notes"] = note
    if loudness_db is not None:
        meta["loudness"] = float(loudness_db)
    weights = flatten_weights(model)
    doc = {
        "version": version,
        "metadata": meta,
        "architecture": "LSTM",
        "config": {"num_layers": model.num_layers, "input_size": 1, "hidden_size": model.hidden_size},
        "weights": [float(str(w)) for w in weights],  # str(float32) is the shortest text that reads back to it
        "sample_rate": float(rate),
    }
    text = json.dumps(doc, separators=(",", ":"), allow_nan=False)
    if len(text) > MAX_BYTES:
        raise ValueError(f"{path}: {len(text)} bytes is over the 2 MB limit for weights in git (ADR-0321)")
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    return len(text)


def read_nam(path):
    """Returns (NamLstm, rate) for an LSTM file."""
    with open(path, "r", encoding="utf-8") as f:
        doc = json.load(f)
    if doc.get("architecture") != "LSTM":
        raise ValueError(f"{path}: architecture {doc.get('architecture')!r} is not LSTM")
    cfg = doc["config"]
    model = NamLstm(cfg["num_layers"], cfg["hidden_size"])
    load_flat(model, np.array(doc["weights"], dtype=np.float32))
    return model, float(doc.get("sample_rate", 48000.0))
