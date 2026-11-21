# SPDX-License-Identifier: GPL-3.0-or-later
"""The Shape fit (ADR-0326 §2, plan §3.1 option a1): gradient through the differentiable twin.

Warm start is the ADR-0309 baseline when one is given, else the plugin's
neutral settings. The gate's open/closed decision is not differentiable, so
its threshold is searched on a grid first and then held while the other
parameters descend. The twin is only a training tool: what ships is the
plugin's own fixed DSP at the fitted values, and Verify (C++ render) is the
score, so drift between the twin and the C++ costs quality, never correctness.
"""
import copy
import time

import numpy as np
import torch

from . import losses
from .shape import GATE_OFF_DB, ShapeTwin

GATE_GRID = (GATE_OFF_DB, -60.0, -50.0, -40.0, -30.0, -20.0)
GATE_PROBE_RANGE_DB = -40.0


def _loss_fn(mode, stats, target):
    if mode == "capture":
        return lambda y, idx: losses.paired_loss(y, target[idx])
    return lambda y, idx: losses.unpaired_loss(y, stats)


def search_gate(twin, owner, loss_fn, all_idx):
    """The threshold (or off) that scores best with the rest as it is; sets it on the twin."""
    best = (None, float("inf"))
    saved = copy.deepcopy(twin.state_dict())
    for thr in GATE_GRID:
        twin.gate_threshold_db = thr
        if thr > GATE_OFF_DB:
            twin.set_native({"gate.range": GATE_PROBE_RANGE_DB, "gate.release": 80.0})
        with torch.no_grad():
            val = float(loss_fn(twin(owner[all_idx]), all_idx))
        if val < best[1]:
            best = (thr, val)
        twin.load_state_dict(saved)
    twin.gate_threshold_db = best[0]
    if best[0] > GATE_OFF_DB:
        twin.set_native({"gate.range": GATE_PROBE_RANGE_DB, "gate.release": 80.0})
    return best


def fit_shape(owner, mode, ref=None, target=None, init=None, iters=80, batch=6, lr=0.04, max_seconds=600.0,
              progress=None, cancel=None, seed=0, good_enough=True, rate=48000):
    """Returns (twin, info). owner: [N, L] (np); ref: reference hits (S/M); target: the print (C)."""
    torch.manual_seed(seed)
    gen = torch.Generator().manual_seed(seed)
    owner_t = torch.from_numpy(np.asarray(owner)).double()
    stats = losses.RefStats(torch.from_numpy(np.asarray(ref)).double()) if mode != "capture" else None
    target_t = torch.from_numpy(np.asarray(target)).double() if mode == "capture" else None
    loss_fn = _loss_fn(mode, stats, target_t)
    n = owner_t.shape[0]
    all_idx = torch.arange(n)
    twin = ShapeTwin(rate=rate, values=init)
    with torch.no_grad():
        start_loss = float(loss_fn(twin(owner_t), all_idx))
    # The gate is searched only when the baseline did not already decide it.
    if init is None or "gate.threshold" not in init:
        search_gate(twin, owner_t, loss_fn, all_idx)
    opt = torch.optim.Adam(twin.parameters(), lr=lr)
    best = {"loss": float("inf"), "state": None, "gate": twin.gate_threshold_db, "iter": -1}
    history, t0, stale = [], time.time(), 0
    stop = "done"
    for it in range(iters):
        if cancel is not None and cancel.requested:
            stop = "cancelled"
            break
        if time.time() - t0 > max_seconds:
            stop = "budget"
            break
        for g in opt.param_groups:
            g["lr"] = lr * (0.1 + 0.9 * 0.5 * (1.0 + np.cos(np.pi * it / max(1, iters))))
        idx = torch.randperm(n, generator=gen)[:min(batch, n)]
        y = twin(owner_t[idx])
        loss = loss_fn(y, idx)
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(twin.parameters(), 1.0)
        opt.step()
        twin.clamp_()
        if it % 5 == 4 or it == iters - 1:
            with torch.no_grad():
                full = float(loss_fn(twin(owner_t), all_idx))
            history.append({"iter": it, "loss": full, "seconds": time.time() - t0})
            if progress:
                progress(it + 1, iters, full)
            if full < best["loss"] * 0.995:
                stale = 0
            else:
                stale += 1
            if full < best["loss"]:
                best.update(loss=full, state=copy.deepcopy(twin.state_dict()), gate=twin.gate_threshold_db, iter=it)
            if good_enough and stale >= 4:
                stop = "good_enough"
                break
    if best["state"] is not None:
        twin.load_state_dict(best["state"])
        twin.gate_threshold_db = best["gate"]
    info = {"start_loss": start_loss, "best_loss": best["loss"], "iters": len(history) * 5, "stop": stop,
            "seconds": time.time() - t0, "history": history, "gate_threshold_db": twin.gate_threshold_db}
    return twin, info


def shape_apply(twin, hits):
    """The twin's output on [N, L] hits (np -> np), no gradient."""
    with torch.no_grad():
        return twin(torch.from_numpy(np.asarray(hits)).double()).numpy()
