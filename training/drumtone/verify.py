# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify through C++ (ADR-0326 §2): run the fitted stages through our own code and score that.

`neural-render model` runs a `.nam` through common/dsp/neural, the kernel the
plugin runs, so a Timbre model's score here is the product's. `neural-render
chain` runs the natives of Shape; it exists only in a build that has the chain
command (see README: slice note), so its absence is detected, not assumed, and
the report says which Shape path judged: "cpp" or "twin". Each hit is run on
its own so no state leaks from one to the next.
"""
import os
import subprocess
import tempfile

import numpy as np

from .common import RATE
from sonora_train.wavio import read_wav, write_wav


def render_binary():
    p = os.environ.get("NEURAL_RENDER", "")
    return p if p and os.path.exists(p) else None


def chain_supported(binary):
    """True when this neural-render has the `chain` command (it answers "cannot read" instead of the usage line)."""
    r = subprocess.run([binary, "chain", "/nonexistent/chain.json", "/nonexistent/in.wav", "/nonexistent/out.wav"],
                       capture_output=True, text=True)
    return r.returncode != 0 and "usage:" not in r.stderr


def kernel_hits(binary, nam_path, hits, rate=RATE, block=128):
    """[N, L] hits through the `.nam` in the kernel, each from the silent state."""
    out = []
    with tempfile.TemporaryDirectory() as tmp:
        a, b = os.path.join(tmp, "in.wav"), os.path.join(tmp, "out.wav")
        for h in hits:
            write_wav(a, h.astype(np.float32), rate)
            subprocess.run([binary, "model", nam_path, a, b, "--block", str(block)], check=True, capture_output=True)
            y, _ = read_wav(b)
            out.append(y.astype(np.float64))
    return np.stack(out)


def chain_hits(binary, chain_json, hits, rate=RATE):
    """[N, L] hits through the C++ natives chain (`neural-render chain`)."""
    out = []
    with tempfile.TemporaryDirectory() as tmp:
        c, a, b = (os.path.join(tmp, n) for n in ("chain.json", "in.wav", "out.wav"))
        with open(c, "w", encoding="utf-8") as f:
            f.write(chain_json)
        for h in hits:
            write_wav(a, h.astype(np.float32), rate)
            subprocess.run([binary, "chain", c, a, b], check=True, capture_output=True)
            y, _ = read_wav(b)
            out.append(y.astype(np.float64))
    return np.stack(out)
