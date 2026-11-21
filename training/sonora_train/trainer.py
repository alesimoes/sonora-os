# SPDX-License-Identifier: GPL-3.0-or-later
"""The training loop: truncated back-propagation over random windows.

Each step takes `batch` windows of `seq` samples at random places in the
training signal and runs the LSTM from a zero state; the first `warmup`
samples of each window only bring the state to where a continuous run would
have it, and are left out of the loss. Validation tiles the validation
signal the same way and reports the plain ESR, the number the gate holds.
"""
import copy
import time

import torch

from .dataset import eval_windows, random_windows
from .losses import esr, training_loss


def validate(model, x, y, rate, cfg, device):
    """Plain ESR of the model on a signal, windowed, starting each window from the silent state."""
    warm, chunk = cfg["warmup"], cfg["eval_chunk"]
    xw, yw = eval_windows(x, y, chunk, warm)
    silent = model.silent_state(rate)
    preds = []
    model.eval()
    with torch.no_grad():
        for i in range(0, len(xw), cfg["eval_batch"]):
            xb = xw[i:i + cfg["eval_batch"]].to(device)
            n = xb.shape[0]
            state = tuple(s.expand(-1, n, -1).contiguous().to(device) for s in silent)
            p, _ = model(xb, state)
            preds.append(p[:, warm:].cpu())
    pred = torch.cat(preds)
    return float(esr(yw[:, warm:], pred))


def train(model, train_pair, val_pair, cfg, device, log=print, seed=0):
    x, y, rate = train_pair
    vx, vy, _ = val_pair
    gen = torch.Generator().manual_seed(seed)
    model.to(device)
    opt = torch.optim.Adam(model.parameters(), lr=cfg["lr"])
    epochs = cfg["epochs"]
    gamma = (cfg["lr_final"] / cfg["lr"]) ** (1.0 / max(1, epochs - 1))
    sched = torch.optim.lr_scheduler.ExponentialLR(opt, gamma)
    warm, seq, batch = cfg["warmup"], cfg["seq"], cfg["batch"]
    steps = max(1, int(len(x) // (batch * (seq - warm)) * cfg.get("epoch_fraction", 1.0)))
    best = {"esr": float("inf"), "epoch": -1, "state": None}
    history = []
    t_start = time.time()
    for epoch in range(epochs):
        model.train()
        t0 = time.time()
        running = 0.0
        for _ in range(steps):
            xb, yb = random_windows(x, y, batch, seq, gen)
            xb, yb = xb.to(device), yb.to(device)
            pred, _ = model(xb)
            loss = training_loss(yb[:, warm:], pred[:, warm:], cfg["preemph"], cfg["weight_pre"], cfg["weight_plain"])
            opt.zero_grad(set_to_none=True)
            loss.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), cfg["clip"])
            opt.step()
            running += float(loss.detach())
        sched.step()
        val = validate(model, vx, vy, rate, cfg, device)
        if val < best["esr"]:
            best = {"esr": val, "epoch": epoch, "state": copy.deepcopy(model.state_dict())}
        history.append({"epoch": epoch, "loss": running / steps, "val_esr": val, "seconds": time.time() - t0})
        log(f"epoch {epoch + 1}/{epochs} loss {running / steps:.5f} val ESR {val:.5f} "
            f"lr {opt.param_groups[0]['lr']:.2e} {time.time() - t0:.1f} s")
    model.load_state_dict(best["state"])
    return {"best_epoch": best["epoch"], "best_val_esr": best["esr"], "history": history,
            "seconds": time.time() - t_start, "steps_per_epoch": steps}
