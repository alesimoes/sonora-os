# SPDX-License-Identifier: GPL-3.0-or-later
"""The dataset: rendered by neural-render from a signal list, hashed, windowed.

Nothing here is downloaded or recorded: the (input, target) pairs are our
own signals through our own processor (ADR-0321 §2), so the card's dataset
entries say source "generated", licence "own".
"""
import hashlib
import json
import os
import subprocess

import numpy as np
import torch

from .wavio import read_wav


def sha256_files(*paths):
    """sha256 of the files' bytes in order: the id a card records for a (input, target) pair."""
    h = hashlib.sha256()
    for p in paths:
        with open(p, "rb") as f:
            for block in iter(lambda: f.read(1 << 20), b""):
                h.update(block)
    return h.hexdigest()


def sha256_text(path):
    return sha256_files(path)


def render_dataset(render_bin, job_path, out_dir):
    """Runs `neural-render render`; returns {set: {"in", "out", "sha256", "frames"}} and the rate."""
    os.makedirs(out_dir, exist_ok=True)
    subprocess.run([render_bin, "render", job_path, out_dir], check=True)
    with open(os.path.join(out_dir, "render.json"), encoding="utf-8") as f:
        report = json.load(f)
    sets = {}
    for name, info in report["sets"].items():
        a, b = os.path.join(out_dir, f"{name}.in.wav"), os.path.join(out_dir, f"{name}.out.wav")
        sets[name] = {"in": a, "out": b, "sha256": sha256_files(a, b), "frames": info["frames"],
                      "latency": info["latency"]}
    return sets, float(report["rate"])


def load_pair(entry):
    x, rx = read_wav(entry["in"])
    y, ry = read_wav(entry["out"])
    if rx != ry or len(x) != len(y):
        raise ValueError(f"{entry['in']}: input and target differ in rate or length")
    return torch.from_numpy(x), torch.from_numpy(y), float(rx)


def random_windows(x, y, batch, seq, generator):
    """[batch, seq] windows at random offsets; the first `warmup` samples are the caller's to drop."""
    starts = torch.randint(0, len(x) - seq, (batch,), generator=generator)
    idx = starts.unsqueeze(1) + torch.arange(seq).unsqueeze(0)
    return x[idx], y[idx]


def eval_windows(x, y, chunk, warm):
    """Tiles the signal in windows of `chunk` samples, each preceded by `warm` of context.

    Returns (xw, yw), both [n, warm + chunk]; the last window is padded with
    silence on both sides, which adds nothing to either sum of the ESR.
    """
    n = len(x)
    n_win = int(np.ceil(n / chunk))
    total = n_win * chunk
    xp = torch.zeros(warm + total)
    yp = torch.zeros(warm + total)
    xp[warm:warm + n] = x
    yp[warm:warm + n] = y
    idx = torch.arange(n_win).unsqueeze(1) * chunk + torch.arange(warm + chunk).unsqueeze(0)
    return xp[idx], yp[idx]
