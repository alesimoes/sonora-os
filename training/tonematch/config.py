# SPDX-License-Identifier: GPL-3.0-or-later
"""Budgets and hyper-parameters (ADR-0324 section 6; plan section 3.4).

Fast is the default budget: 45 minutes of CPU per reference (10 on a GPU).
The step counts below are what that budget buys on the owner's laptop CPU
at 8 threads, recorded from `report.json` timings (README, "Measured").
`quick` is for the test suite: a few seconds, tiny steps.
"""
import copy

COMMON = {
    "warmup": 1024, "seq": 9216, "batch": 8, "clip": 5.0, "preemph": 0.85, "weight_pre": 1.0, "weight_plain": 1.0,
    "eval_chunk": 8192, "eval_batch": 64, "threads": 8,
}

PAIRED = {
    **COMMON, "steps": 3000, "lr": 4e-3, "lr_final": 2e-4, "weight_mrstft": 0.5, "eval_every": 250,
    "seq": 4096, "warmup": 1024, "batch": 24, "train_fraction": 0.8,
}

UNPAIRED = {
    **COMMON,
    "warm_steps": 400, "warm_lr": 3e-3, "weight_mrstft": 0.25,
    "steps": 1500, "lr": 1e-3, "lr_final": 1e-4, "eval_every": 100,
    "w_spectrum": 1.0, "w_feature": 1.0, "anchor_start": 4.0, "w_adv": 0.05, "critic_lr": 2e-4,
    "adv_patches": 32,
}

BUDGETS = {
    # name: (seconds, step multiplier on the tables above)
    "fast": (45 * 60, 1.0),
    "best": (90 * 60, 2.0),
    "quick": (None, None),  # tests: set explicitly
}

QUICK_PAIRED = {**PAIRED, "steps": 120, "eval_every": 40, "seq": 2048, "warmup": 512, "batch": 16, "eval_chunk": 4096}
QUICK_UNPAIRED = {**UNPAIRED, "warm_steps": 60, "steps": 60, "eval_every": 30, "seq": 8192 + 512, "warmup": 512,
                  "batch": 4, "adv_patches": 8}


def scaled(table, factor):
    out = copy.deepcopy(table)
    for k in ("steps", "warm_steps"):
        if k in out:
            out[k] = max(1, int(out[k] * factor))
    return out


def for_budget(kind, budget):
    """(config dict, seconds cap) for kind "paired"|"unpaired" and budget "fast"|"best"|"quick"."""
    base = PAIRED if kind == "paired" else UNPAIRED
    if budget == "quick":
        return copy.deepcopy(QUICK_PAIRED if kind == "paired" else QUICK_UNPAIRED), None
    seconds, factor = BUDGETS[budget]
    return scaled(base, factor), seconds
