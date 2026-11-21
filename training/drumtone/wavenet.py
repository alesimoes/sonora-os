# SPDX-License-Identifier: GPL-3.0-or-later
"""The feather WaveNet of the `.nam` format, as common/dsp/neural/wavenet.cpp runs it.

Architecture (format 0.5, the NAM project's open `.nam` format, MIT; the
arithmetic is ours, written from the kernel's own description in
common/dsp/include/sonora/dsp/neural/wavenet.h): array a re-channels its
input with a 1x1 convolution; each layer is a causal dilated convolution plus
bias plus the raw input times a per-channel mixin, an activation, whose result
is added to the array's head sum and, through a 1x1 residual (with bias), to
the layer's input; the head is a 1x1 convolution (bias per `head_bias`) that
seeds the next array's head sum; the last array's one head channel times the
head scale is the output.

The kernel starts from the state reached after silence. Here a signal is
left-padded with `receptive_field` zeros and every convolution is "valid", so
each computed value is exactly the one the kernel holds after infinite
silence, with no padding artefact: parity is by construction and measured
(tests/test_wavenet.py, `tools/train.sh drumtone-parity`).
"""
import json

import numpy as np
import torch
from torch import nn

NAM_VERSION = "0.5.4"
MAX_BYTES = 2 * 1024 * 1024   # ADR-0321 §6

FEATHER = [
    {"input_size": 1, "channels": 8, "head_size": 4, "kernel_size": 3, "dilations": [1, 2, 4, 8, 16, 32, 64],
     "head_bias": False},
    {"input_size": 8, "channels": 4, "head_size": 1, "kernel_size": 3,
     "dilations": [128, 256, 512, 1, 2, 4, 8, 16, 32, 64, 128, 256, 512], "head_bias": True},
]
# A smaller net for tests: three layers, a few hundred samples of receptive field.
NANO = [
    {"input_size": 1, "channels": 4, "head_size": 1, "kernel_size": 3, "dilations": [1, 2, 4, 8], "head_bias": True},
]


def receptive_field(arrays):
    return sum(d * (a["kernel_size"] - 1) for a in arrays for d in a["dilations"])


class _Layer(nn.Module):
    def __init__(self, c, k, d):
        super().__init__()
        self.d, self.k = d, k
        self.conv = nn.Conv1d(c, c, k, dilation=d)
        self.mixin = nn.Conv1d(1, c, 1, bias=False)
        self.res = nn.Conv1d(c, c, 1)


class WaveNet(nn.Module):
    def __init__(self, arrays=None, head_scale=0.1):
        super().__init__()
        self.arrays = [dict(a) for a in (arrays or FEATHER)]
        self.rechannel = nn.ModuleList()
        self.layers = nn.ModuleList()
        self.heads = nn.ModuleList()
        for a in self.arrays:
            self.rechannel.append(nn.Conv1d(a["input_size"], a["channels"], 1, bias=False))
            self.layers.append(nn.ModuleList([_Layer(a["channels"], a["kernel_size"], d) for d in a["dilations"]]))
            self.heads.append(nn.Conv1d(a["channels"], a["head_size"], 1, bias=a["head_bias"]))
        self.head_scale = nn.Parameter(torch.tensor(float(head_scale)))
        self.rf = receptive_field(self.arrays)
        for m in self.modules():
            if isinstance(m, nn.Conv1d):
                nn.init.normal_(m.weight, 0.0, 0.3 / np.sqrt(m.weight.shape[1] * m.weight.shape[2]))
                if m.bias is not None:
                    nn.init.zeros_(m.bias)

    def forward(self, x):
        """x: [B, T] -> [B, T], the response from the silent state (the kernel's prewarm)."""
        n = x.shape[1]
        cond = nn.functional.pad(x, (self.rf, 0)).unsqueeze(1)   # [B, 1, rf + T], the mixin's input
        h = self.rechannel[0](cond)
        head = torch.zeros(h.shape[0], self.arrays[0]["channels"], h.shape[2], dtype=h.dtype)
        for ai in range(len(self.arrays)):
            if ai > 0:
                h = self.rechannel[ai](h)
            # Every tensor is right-aligned with `cond`: a valid convolution drops its oldest samples.
            for layer in self.layers[ai]:
                shrink = layer.d * (layer.k - 1)
                z = torch.tanh(layer.conv(h) + layer.mixin(cond[:, :, -(h.shape[2] - shrink):]))
                head = head[:, :, shrink:] + z
                h = h[:, :, shrink:] + layer.res(z)
            head = self.heads[ai](head)
        return head[:, 0, :] * self.head_scale


def weight_count(arrays):
    total = 1  # head scale
    for a in arrays:
        c, k = a["channels"], a["kernel_size"]
        total += c * a["input_size"]
        total += len(a["dilations"]) * (c * c * k + c + c + c * c + c)
        total += a["head_size"] * c + (a["head_size"] if a["head_bias"] else 0)
    return total


def flatten_weights(model):
    """The `.nam` weight list in the kernel's order, head scale last."""
    parts = []
    for ai, a in enumerate(model.arrays):
        parts.append(model.rechannel[ai].weight.detach().cpu().numpy().reshape(-1))
        for layer in model.layers[ai]:
            for t in (layer.conv.weight, layer.conv.bias, layer.mixin.weight, layer.res.weight, layer.res.bias):
                parts.append(t.detach().cpu().numpy().reshape(-1))
        parts.append(model.heads[ai].weight.detach().cpu().numpy().reshape(-1))
        if a["head_bias"]:
            parts.append(model.heads[ai].bias.detach().cpu().numpy().reshape(-1))
    parts.append(np.array([float(model.head_scale)], dtype=np.float32))
    flat = np.concatenate(parts).astype(np.float32)
    assert flat.size == weight_count(model.arrays), "weight count does not match the architecture"
    return flat


def load_flat(model, flat):
    """Inverse of flatten_weights."""
    flat = np.asarray(flat, dtype=np.float32)
    if flat.size != weight_count(model.arrays):
        raise ValueError(f"this WaveNet needs {weight_count(model.arrays)} weights, the file has {flat.size}")
    pos = 0

    def take(t):
        nonlocal pos
        n = t.numel()
        t.copy_(torch.from_numpy(flat[pos:pos + n].copy()).reshape(t.shape))
        pos += n

    with torch.no_grad():
        for ai, a in enumerate(model.arrays):
            take(model.rechannel[ai].weight)
            for layer in model.layers[ai]:
                for t in (layer.conv.weight, layer.conv.bias, layer.mixin.weight, layer.res.weight, layer.res.bias):
                    take(t)
            take(model.heads[ai].weight)
            if a["head_bias"]:
                take(model.heads[ai].bias)
        model.head_scale.copy_(torch.tensor(float(flat[pos])))
    return model


def _layer_json(a, version):
    base = {"input_size": a["input_size"], "condition_size": 1, "channels": a["channels"],
            "kernel_size": a["kernel_size"], "dilations": a["dilations"], "activation": "Tanh"}
    if version.startswith("0.6"):
        # The head as an object and the gating named, the form the 0.6 reference writes.
        base.update({"head": {"out_channels": a["head_size"], "kernel_size": 1, "bias": a["head_bias"]},
                     "gating_mode": "none"})
    else:
        base.update({"head_size": a["head_size"], "gated": False, "head_bias": a["head_bias"]})
    return base


def export_nam(model, path, rate, name, note="", version=NAM_VERSION, loudness_db=None):
    """Writes the `.nam`; returns its size in bytes. Weights as float32's shortest round-trip text."""
    meta = {"name": name, "modeled_by": "Sonora training pipeline (ADR-0321)", "gear_type": "other"}
    if note:
        meta["notes"] = note
    if loudness_db is not None:
        meta["loudness"] = float(loudness_db)
    flat = flatten_weights(model)
    doc = {"version": version, "metadata": meta, "architecture": "WaveNet",
           "config": {"layers": [_layer_json(a, version) for a in model.arrays], "head": None,
                      "head_scale": float(flat[-1])},
           "weights": [float(str(w)) for w in flat], "sample_rate": float(rate)}
    text = json.dumps(doc, separators=(",", ":"), allow_nan=False)
    if len(text) > MAX_BYTES:
        raise ValueError(f"{path}: {len(text)} bytes is over the 2 MB limit for weights in git (ADR-0321)")
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    return len(text)


def read_nam(path):
    """(WaveNet, rate) for a WaveNet `.nam` in the layout export_nam writes (0.5 or 0.6)."""
    with open(path, "r", encoding="utf-8") as f:
        doc = json.load(f)
    if doc.get("architecture") != "WaveNet":
        raise ValueError(f"{path}: architecture {doc.get('architecture')!r} is not WaveNet")
    arrays = []
    for lc in doc["config"]["layers"]:
        head = lc.get("head")
        arrays.append({"input_size": lc["input_size"], "channels": lc["channels"], "kernel_size": lc["kernel_size"],
                       "dilations": list(lc["dilations"]),
                       "head_size": head["out_channels"] if head else lc["head_size"],
                       "head_bias": head["bias"] if head else lc["head_bias"]})
    model = WaveNet(arrays)
    load_flat(model, np.array(doc["weights"], dtype=np.float32))
    return model, float(doc.get("sample_rate", 48000.0))
