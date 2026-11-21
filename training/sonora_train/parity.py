# SPDX-License-Identifier: GPL-3.0-or-later
"""Export parity: PyTorch's output against our C++ kernel's, on one signal.

The kernel (common/dsp/neural) is what the product runs, so a `.nam` we
export is only right if it computes the same numbers there. The limit is
ADR-0321 §7's: max abs difference <= 1e-5. The kernel's tanh and sigmoid
are rational approximations (<= 3.5e-7 each, vec_math.h), PyTorch's are
exact, so the difference is that error, carried through the recurrence.

    tools/train.sh parity CONFIG [--nam FILE] [--fixture FILE.wav]
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile

import numpy as np
import torch

from .nam_io import read_nam
from .wavio import read_wav, write_wav

LIMIT = 1e-5


def torch_output(model, x, rate):
    """The model's output as the kernel computes it: from the prewarmed silent state."""
    model.eval()
    with torch.no_grad():
        state = model.silent_state(rate)
        y, _ = model(torch.from_numpy(np.asarray(x, dtype=np.float32)).unsqueeze(0), state)
    return y[0].numpy()


def kernel_output(render_bin, nam_path, x, rate, generic=False, block=128):
    with tempfile.TemporaryDirectory() as tmp:
        a, b = os.path.join(tmp, "in.wav"), os.path.join(tmp, "out.wav")
        write_wav(a, x, rate)
        cmd = [render_bin, "model", nam_path, a, b, "--block", str(block)] + (["--generic"] if generic else [])
        subprocess.run(cmd, check=True)
        y, _ = read_wav(b)
    return y


def max_abs_diff(nam_path, x, rate, render_bin, generic=False):
    model, file_rate = read_nam(nam_path)
    if file_rate != rate:
        raise ValueError(f"the model is for {file_rate} Hz, the signal is {rate} Hz")
    a = torch_output(model, x, rate)
    b = kernel_output(render_bin, nam_path, x, rate, generic)
    return float(np.max(np.abs(a - b))), a, b


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("config")
    ap.add_argument("--nam")
    ap.add_argument("--fixture")
    args = ap.parse_args(argv)
    here = os.path.dirname(os.path.abspath(args.config))
    with open(args.config, encoding="utf-8") as f:
        cfg = json.load(f)
    nam = args.nam or os.path.normpath(os.path.join(here, cfg["export"]["path"]))
    fixture = args.fixture or os.path.normpath(os.path.join(here, cfg["export"]["parity_fixture"]))
    x, rate = read_wav(fixture)
    worst = 0.0
    for generic in (True, False):
        diff, _, _ = max_abs_diff(nam, x, rate, os.environ["NEURAL_RENDER"], generic)
        print(f"parity {os.path.basename(nam)}: {len(x)} samples, {'generic' if generic else 'simd'} table, "
              f"max abs diff {diff:.3e} (limit {LIMIT:.0e})")
        worst = max(worst, diff)
    return 0 if worst <= LIMIT else 1


if __name__ == "__main__":
    sys.exit(main())
