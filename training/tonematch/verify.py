# SPDX-License-Identifier: GPL-3.0-or-later
"""Verification through the C++ kernel and the choice between network and chain (ADR-0324 section 3).

PyTorch's output is the trainer's working copy. The shipped path is the
exported file run by common/dsp/neural, so the verdict is scored on that
output (and the export is checked against PyTorch with the 1e-5 parity of
ADR-0321). The kept result is the lower score of {network, baseline}; a
network that does not beat the baseline is dropped, which is how the product
is never worse than the chain it started from.

The level of a fitted model is restored here: the features are level-free,
so the fit leaves the gain free, and the export scales the head layer (a
linear map, so the scale is exact) to the reference's gated RMS.
"""
import copy
import os

import numpy as np
import torch

from sonora_train import parity
from sonora_train.nam_io import export_nam

from . import features as F
from .runner import score_output


def level_matched(model, ref, out, rate):
    """A copy of `model` whose output has the reference's gated RMS on the signal that produced `out`."""
    g = float(F.gated_rms(ref, rate) / F.gated_rms(out, rate))
    m = copy.deepcopy(model)
    with torch.no_grad():
        m.head.weight.mul_(g)
        m.head.bias.mul_(g)
    return m, g


def esr_np(target, pred):
    t, p = np.asarray(target, np.float64), np.asarray(pred, np.float64)
    return float(np.sum((t - p) ** 2) / (np.sum(t ** 2) + 1e-18))


def kernel_score(render_bin, model, x, ref_bundle, rate, mode, workdir, name, version, truth=None):
    """Exports `model`, runs it through the kernel on `x`; returns (score, residuals, output, parity_diff, nam_path)."""
    path = os.path.join(workdir, name + ".nam")
    export_nam(model, path, rate, name, version=version)
    y = parity.kernel_output(render_bin, path, x.numpy(), rate)
    ref_probe = x[: int(5 * rate)].numpy()
    diff, _, _ = parity.max_abs_diff(path, ref_probe, rate, render_bin)
    extra = {"esr": esr_np(truth, y)} if truth is not None else None
    sc, res = score_output(ref_bundle, torch.from_numpy(y), rate, mode, extra=extra)
    return sc, res, y, diff, path


def baseline_signal_score(ref_bundle, signal, rate, mode, truth=None):
    extra = {"esr": esr_np(truth, signal.numpy())} if truth is not None else None
    return score_output(ref_bundle, signal, rate, mode, extra=extra)


# The kernel's tanh and sigmoid differ from PyTorch's by up to 1e-5 (parity), which moves a score by a
# hair; a network must beat the chain by half a percent to displace it, so a tie never swaps them.
NEURAL_MARGIN = 0.995


def choose(neural_score, baseline_score):
    """"neural" only when it beats the baseline by the margin, else "chain": the never-worse rule."""
    if np.isfinite(neural_score) and neural_score < baseline_score * NEURAL_MARGIN:
        return "neural"
    return "chain"
