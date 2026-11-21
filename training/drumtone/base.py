# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh drumtone-base CLASS: the identity-distilled feather a Timbre fit starts from.

A freshly initialised net has to un-learn noise before it can learn a reference;
one taught y = x on our own generated hits (gen.py, many voices, noise floor)
starts as a transparent stage, so a fit that learns nothing leaves Shape's sound
alone. The weights are about 60 KB (3 026 numbers), inside the 2 MB the repo
allows (ADR-0321 §6). Data: generated here, licence "own". Writing the manifest
entry and the card is a separate step (plugins/native/models is the plugin
owner's); this command only produces the file and says its sha256 and error.
"""
import argparse
import sys

import numpy as np
import torch

from sonora_train.dataset import sha256_files

from . import gen, timbre_fit, wavenet
from .common import CLASSES, RATE


def build(cls, steps, seed, arch=None):
    rng = np.random.default_rng(seed)
    sig = np.concatenate([gen.render_hits(cls, gen.varied_voice(cls, rng, 0.3), 4, seed=seed + i)
                          for i in range(12)])
    sig = sig + 10.0 ** (-50.0 / 20.0) * rng.standard_normal(sig.shape)   # a noise floor of -50 dBFS
    net = timbre_fit.new_net(arch, seed)
    esr = timbre_fit.distill_identity(net, sig, steps=steps, lr=0.005, seed=seed)
    return net, esr


def main(argv=None):
    ap = argparse.ArgumentParser(prog="drumtone-base", description=__doc__.split("\n")[0])
    ap.add_argument("cls", choices=CLASSES)
    ap.add_argument("--steps", type=int, default=600)
    ap.add_argument("--seed", type=int, default=20261121)
    ap.add_argument("--threads", type=int, default=8)
    ap.add_argument("--out", default="")
    a = ap.parse_args(sys.argv[1:] if argv is None else argv)
    torch.set_num_threads(a.threads)
    net, esr = build(a.cls, a.steps, a.seed)
    path = a.out or f"drumtone/base/sonora-drum-feather-{a.cls}-identity.nam"
    size = wavenet.export_nam(net, path, RATE, f"Sonora drum feather base ({a.cls}), identity",
                              note="Identity-distilled start for a Tone Match Drum Timbre fit (training/drumtone/base.py).")
    print(f"drumtone-base: {path} ({size} bytes), identity ESR {esr:.5f}, sha256 {sha256_files(path)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
