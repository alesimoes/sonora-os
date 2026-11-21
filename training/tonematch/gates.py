# SPDX-License-Identifier: GPL-3.0-or-later
"""Residuals, gates, the score and the tier (ADR-0324 section 4).

A residual is a feature's distance between the reference and the model's
output, in the feature's own unit. A gate is the largest residual a tier
allows. The score is the mean of residual / gate over the features a mode
can measure (lower is better; 1.0 means every feature sits exactly on its
gate), the one number the baseline, the network and the verification are
compared by. Everything is measured on the exported file run through the C++
kernel; nothing here reads a PyTorch output as the verdict.

The "exact" gates exist only for the paired mode, which is the one with an
aligned truth: ESR is read there and nowhere else.
"""
import math

import torch

from .features import HARMONICS

TIERS = ("exact", "matched", "approximate")
CEILING = {"capture": "exact", "isolated": "matched", "mix": "approximate"}

# Plan section 1.1 / ADR-0324 section 4. The approximate row is ADR-0309's
# spectrum 1.5 dB and harmonic 3 dB with the remaining figures relaxed by
# the same ratio (starting values, to be tuned by the synthetic suite).
GATES = {
    "exact": {"esr": 0.02, "spectrum": 0.5, "harmonic": 1.0, "crest": 0.5},
    "matched": {"spectrum": 1.0, "mfcc": 1.5, "harmonic": 2.0, "odd_even": 1.5, "dist_slope": 1.5,
                "crest": 1.0, "decay_pct": 15.0, "fizz": 1.5},
    "approximate": {"spectrum": 1.5, "mfcc": 2.5, "harmonic": 3.0, "odd_even": 2.5, "dist_slope": 3.0,
                    "crest": 2.0, "decay_pct": 25.0, "fizz": 2.5},
}
UNITS = {"esr": "ratio", "spectrum": "dB", "mfcc": "dB", "odd_even": "dB", "dist_slope": "dB/10dB",
         "crest": "dB", "decay_pct": "%", "fizz": "dB"}
for _k in HARMONICS:
    UNITS[f"h{_k}"] = "dB"


def gate_for(name, tier):
    table = GATES[tier]
    key = "harmonic" if name.startswith("h") and name[1:].isdigit() else name
    return table.get(key)


def residuals(ref, out):
    """{name: residual or None}. None = not measurable on this pair (reason in `unmeasured`)."""
    r = {"spectrum": float((ref["ltas"] - out["ltas"]).abs().mean()),
         "mfcc": float(torch.linalg.norm(ref["mfcc"] - out["mfcc"])),
         "crest": abs(float(ref["crest"] - out["crest"])),
         "fizz": abs(float(ref["fizz"] - out["fizz"]))}
    if ref["valid"] and out["valid"]:
        for i, k in enumerate(HARMONICS):
            r[f"h{k}"] = abs(float(ref["harm"][i] - out["harm"][i]))
        r["odd_even"] = abs(float(ref["odd_even"] - out["odd_even"]))
        r["dist_slope"] = abs(float(ref["slope"] - out["slope"]))
    else:
        for k in HARMONICS:
            r[f"h{k}"] = None
        r["odd_even"] = r["dist_slope"] = None
    if ref["decay"] is not None and out["decay"] is not None and ref["decay"] > 1e-6:
        r["decay_pct"] = 100.0 * abs(out["decay"] - ref["decay"]) / ref["decay"]
    else:
        r["decay_pct"] = None
    return r


def score(res, tier):
    """Mean residual/gate over the measurable features of `tier`; inf if none."""
    terms = []
    for name, v in res.items():
        g = gate_for(name, tier)
        if v is not None and g is not None and math.isfinite(v):
            terms.append(v / g)
    return sum(terms) / len(terms) if terms else float("inf")


def passes(res, tier):
    """True when every measurable feature is inside the tier's gates (unmeasured ones are listed, not passed)."""
    if tier == "exact" and res.get("esr") is None:
        return False  # "exact" means an aligned truth was measured; without ESR it is never claimed
    for name, v in res.items():
        g = gate_for(name, tier)
        if g is None:
            continue
        if v is None or not math.isfinite(v) or v > g:
            return False
    return True


def tier_reached(res, mode):
    """The best tier within the mode's ceiling whose gates all pass, else "not_reached"."""
    for tier in TIERS[TIERS.index(CEILING[mode]):]:
        if passes(res, tier):
            return tier
    return "not_reached"


def feature_rows(res, mode):
    """The report's `features` rows, against the mode's ceiling gates, each miss with its reason."""
    tier = CEILING[mode]
    rows = []
    for name, v in res.items():
        g = gate_for(name, tier)
        if g is None:
            continue
        if v is None:
            rows.append({"name": name, "unit": UNITS[name], "residual": 0.0, "gate": g, "passed": False,
                         "reason": "not measurable: too few sustained notes in the reference or the model output"})
            continue
        ok = v <= g
        reason = "" if ok else f"{_label(name)}: residual {v:.2f} {UNITS[name]} - beyond what the model reached (gate {g:g})"
        rows.append({"name": name, "unit": UNITS[name], "residual": float(v), "gate": float(g), "passed": ok,
                     "reason": reason})
    return rows


def _label(name):
    if name.startswith("h") and name[1:].isdigit():
        return f"Harmonic {name[1:]}"
    return {"spectrum": "Spectrum", "mfcc": "Spectral shape", "odd_even": "Odd/even balance",
            "dist_slope": "Distortion vs level", "crest": "Crest", "decay_pct": "Decay", "fizz": "Fizz",
            "esr": "Capture error"}.get(name, name)


def live_scores(res):
    """A compact name -> residual map for the progress line (measurable features only)."""
    return {k: v for k, v in res.items() if v is not None}
