# SPDX-License-Identifier: GPL-3.0-or-later
"""The Timbre fit (ADR-0326 §2, ADR-0324 step 4 re-aimed at hits).

A feather WaveNet sits after Shape. It starts as an identity (distilled once
per class on our own generated hits), so a fit that learns nothing leaves the
sound as Shape made it. Modes S and M have no aligned truth: the loss is the
hit-distribution distance of `losses.unpaired_loss` plus a teacher anchor
(the distance to what Shape already made) whose weight decays, so the net
moves only as far as the reference asks. Mode C has the print of the same hits
and uses the paired ESR + multi-resolution loss. The net is kept only if it
beats the Shape-only sound on the held-out hits; otherwise the report says
"Not reached by the network" and Shape alone is the answer. The receptive
field (about 4 000 samples for the feather) is why Timbre shapes spectral and
saturation detail but cannot lengthen a decay.
"""
import copy
import time

import numpy as np
import torch

from . import losses
from .wavenet import FEATHER, WaveNet

ANCHOR_START, ANCHOR_END = 1.0, 0.1


def distill_identity(net, signals, steps=300, batch=8, seq=4096, lr=0.01, seed=0, progress=None, cancel=None):
    """Teaches `net` y = x on generated signals; returns the final plain ESR on a fresh draw."""
    gen = torch.Generator().manual_seed(seed)
    x_all = torch.from_numpy(np.asarray(signals)).float()
    opt = torch.optim.Adam(net.parameters(), lr=lr)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, steps, eta_min=lr * 0.05)
    for s in range(steps):
        if cancel is not None and cancel.requested:
            break
        rows = torch.randint(0, x_all.shape[0], (batch,), generator=gen)
        starts = torch.randint(0, x_all.shape[1] - seq, (batch,), generator=gen)
        idx = starts.unsqueeze(1) + torch.arange(seq).unsqueeze(0)
        xb = x_all[rows.unsqueeze(1), idx]
        y = net(xb)
        loss = ((y - xb) ** 2).sum() / ((xb ** 2).sum() + 1e-9)
        d = lambda v: v[:, 1:] - 0.85 * v[:, :-1]
        loss = loss + ((d(y) - d(xb)) ** 2).sum() / ((d(xb) ** 2).sum() + 1e-9)
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 2.0)
        opt.step()
        sched.step()
        if progress and s % 25 == 24:
            progress(s + 1, steps, float(loss))
    with torch.no_grad():
        y = net(x_all[:4].float())
        return float(((y - x_all[:4]) ** 2).sum() / ((x_all[:4] ** 2).sum() + 1e-9))


def _apply(net, x, chunk=4):
    """The net on [N, L] float hits, in chunks to bound memory."""
    outs = []
    with torch.no_grad():
        for i in range(0, x.shape[0], chunk):
            outs.append(net(x[i:i + chunk]))
    return torch.cat(outs)


def score(net, x, mode, stats, target):
    """The loss the fit minimises, on all of x, no gradient; net=None scores the input as it is."""
    with torch.no_grad():
        y = x if net is None else _apply(net, x)
        y = y.double()
        return float(losses.paired_loss(y, target.double()) if mode == "capture" else losses.unpaired_loss(y, stats))


def fit_timbre(net, shaped, mode, ref=None, target=None, held=None, steps=200, batch=4, lr=0.004, max_seconds=900.0,
               progress=None, cancel=None, seed=0, good_enough=True):
    """Fits `net` in place on `shaped` [N, L] (Shape's output on the owner hits). Returns info.

    held: indices of hits left out of the fit and used for the keep-or-drop decision.
    """
    gen = torch.Generator().manual_seed(seed)
    x = torch.from_numpy(np.asarray(shaped)).float()
    n = x.shape[0]
    held = list(held or [])
    fit_idx = torch.tensor([i for i in range(n) if i not in held])
    held_idx = torch.tensor(held if held else list(range(n)))
    stats = losses.RefStats(torch.from_numpy(np.asarray(ref)).double()) if mode != "capture" else None
    tgt = torch.from_numpy(np.asarray(target)).float() if mode == "capture" else None
    t_held = tgt[held_idx] if tgt is not None else None
    shape_only = score(None, x[held_idx], mode, stats, t_held)
    start = score(net, x[held_idx], mode, stats, t_held)
    opt = torch.optim.Adam(net.parameters(), lr=lr)
    best = {"loss": start, "state": copy.deepcopy(net.state_dict()), "step": -1}
    history, t0, stale, stop = [], time.time(), 0, "done"
    for s in range(steps):
        if cancel is not None and cancel.requested:
            stop = "cancelled"
            break
        if time.time() - t0 > max_seconds:
            stop = "budget"
            break
        frac = s / max(1, steps - 1)
        for g in opt.param_groups:
            g["lr"] = lr * (0.05 + 0.95 * 0.5 * (1.0 + np.cos(np.pi * frac)))
        idx = fit_idx[torch.randperm(len(fit_idx), generator=gen)[:min(batch, len(fit_idx))]]
        xb = x[idx]
        y = net(xb).double()
        if mode == "capture":
            loss = losses.paired_loss(y, tgt[idx].double())
        else:
            lam = ANCHOR_START + (ANCHOR_END - ANCHOR_START) * frac
            loss = losses.unpaired_loss(y, stats) + lam * 0.5 * losses.anchor_loss(y, xb.double())
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 2.0)
        opt.step()
        if s % 10 == 9 or s == steps - 1:
            val = score(net, x[held_idx], mode, stats, t_held)
            history.append({"step": s + 1, "train_loss": float(loss), "held_loss": val,
                            "seconds": time.time() - t0})
            if progress:
                progress(s + 1, steps, val)
            stale = 0 if val < best["loss"] * 0.995 else stale + 1
            if val < best["loss"]:
                best.update(loss=val, state=copy.deepcopy(net.state_dict()), step=s)
            if good_enough and stale >= 6:
                stop = "good_enough"
                break
    net.load_state_dict(best["state"])
    return {"shape_only_loss": shape_only, "start_loss": start, "best_loss": best["loss"], "best_step": best["step"],
            "beats_shape": bool(best["loss"] < shape_only * 0.98), "stop": stop, "seconds": time.time() - t0,
            "history": history}


def new_net(arrays=None, seed=0):
    torch.manual_seed(seed)
    return WaveNet(arrays or FEATHER)


def apply_net(net, hits):
    """np [N, L] -> np [N, L] through the net (float32, as the kernel runs it)."""
    return _apply(net, torch.from_numpy(np.asarray(hits)).float()).numpy()
