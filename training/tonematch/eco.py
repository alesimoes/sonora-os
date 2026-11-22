# SPDX-License-Identifier: GPL-3.0-or-later
"""The eco variant (ADR-0324 section 6): a smaller LSTM distilled from the fitted one.

Chosen automatically at load when the full model is refused by class E
(ADR-0011 section 3.5). It learns the fitted model's own output on the
owner's DI, so it needs no reference and no chain: a plain paired fit with
the fitted network as the truth. The last fifth of the DI is held out for
its ESR, recorded in the trainer report.
"""
import torch

from sonora_train.model import NamLstm
from sonora_train.trainer import train

from .runner import model_output

ECO_ARCH = {"num_layers": 1, "hidden_size": 8}


def distill_eco(model, di, rate, epochs, seed=0, device="cpu"):
    """Returns (eco_model, held_out_esr)."""
    y = model_output(model, di, rate)
    cut = int(len(di) * 0.8)
    cfg = {"epochs": epochs, "batch": 32, "seq": 2048, "warmup": 512, "lr": 0.01, "lr_final": 0.0005,
           "preemph": 0.85, "weight_pre": 1.0, "weight_plain": 1.0, "clip": 5.0, "eval_chunk": 8192,
           "eval_batch": 64}
    torch.manual_seed(seed)
    eco = NamLstm(**ECO_ARCH)
    result = train(eco, (di[:cut], y[:cut], rate), (di[cut:], y[cut:], rate), cfg, device, log=lambda *_: None,
                   seed=seed)
    return eco, result["best_val_esr"]
