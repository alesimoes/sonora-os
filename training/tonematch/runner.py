# SPDX-License-Identifier: GPL-3.0-or-later
"""Running a model over a whole signal, and scoring it (PyTorch side).

`model_output` tiles the signal in windows that each start from the silent
state after `warm` samples of context, which is how trainer.validate runs a
model: parallel across windows, so a long DI costs a fraction of a
sample-by-sample pass. The verdict is never this output: verify.py reruns
the exported file through the C++ kernel.
"""
import torch

from sonora_train.dataset import eval_windows

from . import features as F
from . import gates


def model_output(model, x, rate, chunk=8192, warm=1024, batch=64):
    xw, _ = eval_windows(x, x, chunk, warm)
    silent = model.silent_state(rate)
    model.eval()
    preds = []
    with torch.no_grad():
        for i in range(0, len(xw), batch):
            xb = xw[i:i + batch]
            n = xb.shape[0]
            state = tuple(s.expand(-1, n, -1).contiguous() for s in silent)
            p, _ = model(xb, state)
            preds.append(p[:, warm:])
    return torch.cat(preds).reshape(-1)[: len(x)]


def score_output(ref_bundle, out, rate, mode, ltas_fft=8192, extra=None):
    """(score, residuals) of one output signal against a reference bundle, at the mode's ceiling gates."""
    with torch.no_grad():
        bundle = F.extract(out, rate, ltas_fft)
        res = gates.residuals(ref_bundle, bundle)
    if extra:
        res.update(extra)
    return gates.score(res, gates.CEILING[mode]), res
