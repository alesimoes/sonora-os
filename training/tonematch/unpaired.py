# SPDX-License-Identifier: GPL-3.0-or-later
"""Unpaired fine-tune against a reference stem (ADR-0324 section 2, step 4).

Each step runs the model over random windows of the owner's DI and compares
the *distribution* of the result with the reference's: long-term spectrum
at three resolutions, differentiable tone features, a light adversarial
term, plus a teacher anchor that decays (losses.py). Nothing aligns DI
samples with reference samples, because they are two different performances.

Candidates are scored on the whole DI at the mode's ceiling gates
(runner.score_output); the best one is kept. Step 0, the warm-started model,
is the first candidate, so the result never scores worse than the start.
"""
import copy

import torch

from sonora_train.dataset import random_windows

from . import adversarial as adv
from . import features as F
from . import gates
from .losses import unpaired_loss
from .runner import model_output, score_output


class FineTuneResult:
    def __init__(self):
        self.best_state = None
        self.best_score = float("inf")
        self.best_res = {}
        self.best_step = -1
        self.steps_run = 0
        self.stop = "done"
        self.history = []


def _evaluate(model, di, ref_hi, rate, mode, cfg):
    out = model_output(model, di, rate, cfg["eval_chunk"], cfg["warmup"], cfg["eval_batch"])
    return score_output(ref_hi, out, rate, mode)


def finetune(model, di, teacher, ref, rate, cfg, mode, control, progress, baseline_score,
             good_enough=True, seed=0):
    gen = torch.Generator().manual_seed(seed)
    res = FineTuneResult()
    ceiling = gates.CEILING[mode]
    with torch.no_grad():
        ref_hi = F.extract(ref, rate, 8192)
        ref_lo = F.extract(ref, rate, 4096, F.LOSS_SPECS, with_decay=False)
        ref_mel = adv.log_mel(F.normalise(ref, rate).unsqueeze(0), rate) if cfg["w_adv"] > 0 else None
    critic = adv.Critic() if cfg["w_adv"] > 0 else None
    opt = torch.optim.Adam(model.parameters(), lr=cfg["lr"])
    c_opt = torch.optim.Adam(critic.parameters(), lr=cfg["critic_lr"]) if critic else None
    total, warm = cfg["steps"], cfg["warmup"]
    gamma = (cfg["lr_final"] / cfg["lr"]) ** (1.0 / max(1, total - 1))
    sched = torch.optim.lr_scheduler.ExponentialLR(opt, gamma)

    def consider(step):
        sc, r = _evaluate(model, di, ref_hi, rate, mode, cfg)
        res.history.append({"step": step, "score": sc})
        if sc < res.best_score:
            res.best_score, res.best_res, res.best_step = sc, r, step
            res.best_state = copy.deepcopy(model.state_dict())
        return sc, r

    sc, r = consider(0)
    progress.emit("fitting", 0, total, scores=gates.live_scores(r), beats_baseline=res.best_score < baseline_score)
    running = None
    if good_enough and gates.passes(res.best_res, ceiling):
        res.stop = "good_enough"  # the warm start already meets the ceiling's gates
        total_run = 0
    else:
        total_run = total
    for step in range(1, total_run + 1):
        reason = control.stop_reason()
        if reason:
            res.stop = reason
            break
        model.train()
        xb, tb = random_windows(di, teacher, cfg["batch"], cfg["seq"], gen)
        pred, _ = model(xb)
        p, t = pred[:, warm:], tb[:, warm:]
        scale = F.gated_rms(p.reshape(-1), rate)
        out_b = F.extract(p.reshape(-1), rate, 4096, F.LOSS_SPECS, with_decay=False)
        adv_term = torch.zeros(())
        if critic is not None:
            fake = adv.log_mel(p / scale * F.TARGET_RMS, rate)
            real = adv.crops(ref_mel, cfg["adv_patches"], gen)
            fake_c = adv.crops(fake, cfg["adv_patches"], gen)
            c_loss = adv.critic_loss(critic, real, fake_c)
            c_opt.zero_grad(set_to_none=True)
            c_loss.backward()
            c_opt.step()
            adv_term = adv.generator_loss(critic, fake_c)
        loss, parts = unpaired_loss(out_b, ref_lo, p, t, step, total, cfg, adv_term)
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), cfg["clip"])
        opt.step()
        sched.step()
        res.steps_run = step
        running = float(loss.detach()) if running is None else 0.95 * running + 0.05 * float(loss.detach())
        if step % cfg["eval_every"] == 0 or step == total:
            sc, r = consider(step)
            progress.emit("fitting", step, total, loss=running, scores=gates.live_scores(r),
                          beats_baseline=res.best_score < baseline_score)
            if good_enough and gates.passes(res.best_res, ceiling):
                res.stop = "good_enough"
                break
    model.load_state_dict(res.best_state)
    return res
