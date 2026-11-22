# SPDX-License-Identifier: GPL-3.0-or-later
"""Warm start by pseudo-pairs (ADR-0324 section 2, step 3).

The teacher is the owner's DI through the baseline chain (the ADR-0309
CMA-ES result): an aligned (DI, wet) pair that exists even when the
reference has no aligned truth. A few hundred paired steps (ESR, pre-emphasis
ESR and a light multi-resolution STFT term) put the base model near the
chain's sound, so the unpaired fine-tune starts from the baseline's score
and can only improve on it: the best checkpoint is picked by score, and the
warm-started model is the first candidate.
"""
import torch

from sonora_train.dataset import random_windows

from .losses import paired_loss


def warm_start(model, di, teacher, cfg, control, progress, seed=0, on_step=None):
    """Returns the steps run. Stops early on cancel or budget (control.stop_reason())."""
    gen = torch.Generator().manual_seed(seed)
    opt = torch.optim.Adam(model.parameters(), lr=cfg["warm_lr"])
    total, warm = cfg["warm_steps"], cfg["warmup"]
    seq = min(cfg["seq"], 4096 + warm)  # shorter windows: the warm start is about the transfer curve, not the long tail
    batch = cfg["batch"] * 3
    model.train()
    done, running = 0, 0.0
    for step in range(total):
        if control.stop_reason():
            break
        xb, tb = random_windows(di, teacher, batch, seq, gen)
        pred, _ = model(xb)
        loss = paired_loss(tb[:, warm:], pred[:, warm:], cfg)
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), cfg["clip"])
        opt.step()
        done += 1
        running = 0.9 * running + 0.1 * float(loss.detach()) if step else float(loss.detach())
        if step % 20 == 0 or step == total - 1:
            progress.emit("warm_start", done, total, loss=running)
        if on_step:
            on_step(step)
    return done
