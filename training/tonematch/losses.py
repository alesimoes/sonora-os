# SPDX-License-Identifier: GPL-3.0-or-later
"""Losses of the two fits (ADR-0324 section 2, steps 3 and 4).

Paired (capture): ESR + pre-emphasised ESR (the NAM trainer's pair) plus a
multi-resolution STFT term (log-magnitude L1 and spectral convergence at
three sizes, Yamamoto et al. 2020), because ESR alone lets a small model
spend itself on the loud low end.

Unpaired (isolated, mix): no aligned truth exists, so nothing compares
samples. The loss compares what a rig does to a performance in general:
  - the long-term average spectrum at three resolutions (multi-resolution
    STFT log-magnitude, averaged over time so alignment drops out);
  - the differentiable tone features (harmonic profile, odd/even, level
    slope, crest, fizz, spectral shape), each in units of its own gate, so
    a feature at its gate costs about one whatever the unit;
  - a decaying anchor to the teacher (the owner's DI through the baseline
    chain), which keeps the network from drifting into artefacts while the
    distribution terms are still noisy;
  - an optional adversarial term (adversarial.py), kept light.
"""
import torch

from sonora_train.losses import training_loss

from .gates import GATES

MR_SIZES = (256, 1024, 4096)


def mr_stft_loss(target, pred):
    """Mean over sizes of (log-magnitude L1 + spectral convergence); inputs [batch, time]."""
    total = 0.0
    for n in MR_SIZES:
        if target.shape[-1] < n:
            continue
        win = torch.hann_window(n)
        a = torch.stft(target, n, n // 4, window=win, return_complex=True).abs()
        b = torch.stft(pred, n, n // 4, window=win, return_complex=True).abs()
        sc = torch.linalg.norm(a - b) / (torch.linalg.norm(a) + 1e-9)
        lm = torch.mean(torch.abs(torch.log(a + 1e-5) - torch.log(b + 1e-5)))
        total = total + sc + lm
    return total / len(MR_SIZES)


def paired_loss(target, pred, cfg):
    base = training_loss(target, pred, cfg["preemph"], cfg["weight_pre"], cfg["weight_plain"])
    return base + cfg.get("weight_mrstft", 0.0) * mr_stft_loss(target, pred)


def _tone_gate(name):
    """Loss scale of one feature: its Matched gate."""
    return GATES["matched"][name]


def feature_loss(out, ref):
    """Gate-normalised distance of two feature bundles (out has gradients, ref is a constant)."""
    terms = [torch.abs(out["mfcc"] - ref["mfcc"]).mean() * 12 ** 0.5 / _tone_gate("mfcc"),
             torch.abs(out["crest"] - ref["crest"]) / _tone_gate("crest"),
             torch.abs(out["fizz"] - ref["fizz"]) / _tone_gate("fizz")]
    if out["valid"] and ref["valid"]:
        terms.append(torch.abs(out["harm"] - ref["harm"]).mean() / _tone_gate("harmonic"))
        terms.append(torch.abs(out["odd_even"] - ref["odd_even"]) / _tone_gate("odd_even"))
        terms.append(torch.abs(out["slope"] - ref["slope"]) / _tone_gate("dist_slope"))
    return sum(terms) / len(terms)


def spectrum_loss(out, ref):
    """Multi-resolution long-term log spectrum, in dB, divided by the spectrum gate."""
    pairs = list(zip(out["ltas_multi"], ref["ltas_multi"]))
    return sum(torch.abs(a - b).mean() for a, b in pairs) / len(pairs) / _tone_gate("spectrum")


def anchor_weight(step, total, start, floor_ratio=0.05):
    """Teacher anchor: `start` at step 0, decaying geometrically to floor_ratio * start at the end."""
    frac = min(1.0, step / max(1, total))
    return start * floor_ratio ** frac


def unpaired_loss(out_bundle, ref_bundle, pred, teacher, step, total, cfg, adv=0.0):
    """Returns (total, parts) for one step; `pred`/`teacher` are [batch, time] already warm-trimmed."""
    spec = spectrum_loss(out_bundle, ref_bundle)
    feat = feature_loss(out_bundle, ref_bundle)
    w_a = anchor_weight(step, total, cfg["anchor_start"])
    anchor = training_loss(teacher, pred, cfg["preemph"], cfg["weight_pre"], cfg["weight_plain"])
    loss = cfg["w_spectrum"] * spec + cfg["w_feature"] * feat + w_a * anchor + cfg["w_adv"] * adv
    return loss, {"spectrum": float(spec.detach()), "feature": float(feat.detach()), "anchor": float(anchor.detach()),
                  "w_anchor": w_a,
                  "adv": float(adv.detach())}
