# SPDX-License-Identifier: GPL-3.0-or-later
"""Error-to-signal ratio and the training loss.

ESR = sum((y - y_hat)^2) / sum(y^2): the figure the plan's gate (ADR-0322)
holds, and the NAM trainer's own. The training loss adds a pre-emphasised
ESR (a first-order high-pass, y[t] - c y[t-1]) so the net is not allowed to
spend its capacity on the loud low frequencies alone.
"""
import torch


def esr(target, pred, eps=1e-12):
    return torch.sum((target - pred) ** 2) / (torch.sum(target ** 2) + eps)


def pre_emphasis(x, coeff):
    return x[..., 1:] - coeff * x[..., :-1]


def training_loss(target, pred, coeff=0.85, weight_pre=1.0, weight_plain=1.0):
    loss = weight_plain * esr(target, pred)
    if weight_pre > 0.0:
        loss = loss + weight_pre * esr(pre_emphasis(target, coeff), pre_emphasis(pred, coeff))
    return loss
