# SPDX-License-Identifier: GPL-3.0-or-later
"""The eco Timbre variant: a 1x16 LSTM distilled from the fitted feather.

Class E (ADR-0011 §3.5) may refuse the feather at load; the plugin then runs
this smaller net (plan §3.1: "eco LSTM 1x16 always produced"). It learns the
feather's own output on the Shape-processed hits of the owner's track (a
paired ESR fit, the existing sonora_train trainer), so it needs no reference
audio and carries the same licence label as its teacher.
"""
import numpy as np
import torch

from sonora_train.model import NamLstm
from sonora_train.trainer import train

from .common import RATE

GAP = 4800   # 100 ms of silence between hits in the training stream


def stream(hits):
    """The hits end to end with silence between: the signal an LSTM windowed trainer reads."""
    gap = np.zeros(GAP)
    return np.concatenate([np.concatenate([h, gap]) for h in hits]).astype(np.float32)


def distill_eco(x_hits, y_hits, epochs=20, hidden=16, seed=0, log=lambda *_: None, cancel=None):
    """Returns (NamLstm, info). x_hits, y_hits: [N, L] float (the net's input and output)."""
    torch.manual_seed(seed)
    x = torch.from_numpy(stream(x_hits))
    y = torch.from_numpy(stream(y_hits))
    cfg = {"epochs": epochs, "batch": 16, "seq": 2048, "warmup": 512, "lr": 0.01, "lr_final": 0.0005, "preemph": 0.85,
           "weight_pre": 1.0, "weight_plain": 1.0, "clip": 5.0, "eval_chunk": 8192, "eval_batch": 16,
           "epoch_fraction": 1.0}
    model = NamLstm(1, hidden)
    info = train(model, (x, y, float(RATE)), (x, y, float(RATE)), cfg, "cpu", log=log, seed=seed)
    return model.cpu(), info
