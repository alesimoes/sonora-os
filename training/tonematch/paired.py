# SPDX-License-Identifier: GPL-3.0-or-later
"""Paired capture (mode C): NAM-style training on the owner's DI and wet (ADR-0324 section 2).

The owner gives the DI of one performance and the processed signal of the
same performance. They are aligned by cross-correlation (a reamp adds a
constant delay), the last 20 % of the time is held out, and the model is
trained on the rest with ESR, pre-emphasised ESR and a multi-resolution
STFT term. The held-out ESR, through the C++ kernel (verify.py), is the one
number that earns "Exact capture". This is the only mode with an aligned
truth, hence the only "exact".
"""
import copy

import numpy as np
import torch

from sonora_train.dataset import random_windows
from sonora_train.trainer import validate

from . import gates
from .losses import paired_loss


def align(dry, wet, rate, max_lag_s=1.0):
    """Shifts `wet` onto `dry` by the lag that maximises their cross-correlation; returns (dry, wet, lag).

    A positive lag means the wet signal was late (a reamp's converter delay)
    and is advanced by `lag`. Both outputs have the same length, the part the
    two share.
    """
    n = min(len(dry), len(wet))
    d, w = np.asarray(dry[:n], np.float64), np.asarray(wet[:n], np.float64)
    size = 1 << int(np.ceil(np.log2(2 * n)))
    xc = np.fft.irfft(np.fft.rfft(w, size) * np.conj(np.fft.rfft(d, size)), size)
    max_lag = int(max_lag_s * rate)
    lags = np.concatenate([np.arange(0, max_lag + 1), np.arange(-max_lag, 0)])
    vals = np.concatenate([xc[:max_lag + 1], xc[size - max_lag:]])
    lag = int(lags[int(np.argmax(vals))])
    if lag >= 0:
        d2, w2 = dry[: n - lag], wet[lag:n]
    else:
        d2, w2 = dry[-lag:n], wet[: n + lag]
    return d2, w2, lag


def split_held_out(x, y, fraction=0.8):
    """Chronological split: the tail is held out, so no window of it was ever trained on."""
    cut = int(len(x) * fraction)
    return (x[:cut], y[:cut]), (x[cut:], y[cut:])


def fit_capture(model, train_pair, val_pair, rate, cfg, control, progress, baseline_score=float("inf"), good_enough=True, seed=0):
    """Trains on windows; keeps the best held-out ESR. Returns a dict with the state, ESR and stop word."""
    x, y = train_pair
    vx, vy = val_pair
    gen = torch.Generator().manual_seed(seed)
    opt = torch.optim.Adam(model.parameters(), lr=cfg["lr"])
    total, warm, seq = cfg["steps"], cfg["warmup"], cfg["seq"]
    gamma = (cfg["lr_final"] / cfg["lr"]) ** (1.0 / max(1, total - 1))
    sched = torch.optim.lr_scheduler.ExponentialLR(opt, gamma)
    best = {"esr": validate(model, vx, vy, rate, cfg, "cpu"), "step": 0, "state": copy.deepcopy(model.state_dict())}
    stop, running = "done", None
    progress.emit("fitting", 0, total, scores={"esr": best["esr"]}, beats_baseline=best["esr"] < baseline_score)
    for step in range(1, total + 1):
        reason = control.stop_reason()
        if reason:
            stop = reason
            break
        model.train()
        xb, yb = random_windows(x, y, cfg["batch"], seq, gen)
        pred, _ = model(xb)
        loss = paired_loss(yb[:, warm:], pred[:, warm:], cfg)
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), cfg["clip"])
        opt.step()
        sched.step()
        running = float(loss.detach()) if running is None else 0.95 * running + 0.05 * float(loss.detach())
        if step % cfg["eval_every"] == 0 or step == total:
            val = validate(model, vx, vy, rate, cfg, "cpu")
            if val < best["esr"]:
                best = {"esr": val, "step": step, "state": copy.deepcopy(model.state_dict())}
            progress.emit("fitting", step, total, loss=running, scores={"esr": best["esr"]},
                          beats_baseline=best["esr"] < baseline_score)
            if good_enough and best["esr"] <= gates.GATES["exact"]["esr"] * 0.5:
                stop = "good_enough"  # well inside the exact gate: more steps would only chase noise
                break
    model.load_state_dict(best["state"])
    return {"esr": best["esr"], "step": best["step"], "stop": stop}
