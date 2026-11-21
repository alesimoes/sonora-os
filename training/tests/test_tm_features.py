# SPDX-License-Identifier: GPL-3.0-or-later
"""Tone features: what each one measures, on signals whose answer is known (no kernel needed)."""
import math

import numpy as np
import pytest
import torch

from tonematch import features as F

RATE = 48000.0


def tone(f0, seconds, amp=1.0):
    t = np.arange(int(seconds * RATE)) / RATE
    return torch.from_numpy((amp * np.sin(2 * np.pi * f0 * t)).astype(np.float32))


def plucked_levels(f0, drive, levels_db=(-24, -18, -12, -6), seconds=0.5, bias=0.0):
    """Steady notes at several levels through tanh: harmonics from a known memoryless stage."""
    parts = []
    for db in levels_db:
        x = tone(f0, seconds, 10 ** (db / 20))
        y = torch.tanh(drive * x + bias) - math.tanh(bias)
        parts.append(torch.cat([y, torch.zeros(int(0.05 * RATE))]))
    return torch.cat(parts)


def test_bands_cover_100hz_to_the_top_and_sum_to_one():
    w, centres = F.band_matrix(8192, RATE, 12)
    assert centres[0] == pytest.approx(100.0) and centres[-1] <= 12000.0 and centres[-1] > 11000.0
    assert torch.allclose(w.sum(1), torch.ones(w.shape[0]), atol=1e-5)
    w_short, _ = F.band_matrix(512, RATE, 3)  # bands narrower than a bin still have a row
    assert torch.allclose(w_short.sum(1), torch.ones(w_short.shape[0]), atol=1e-5)


def test_normalise_ignores_silence_and_gain():
    x = tone(440, 1.0, 0.3)
    padded = torch.cat([x, torch.zeros(48000 * 3)])
    a, b = float(F.gated_rms(x, RATE)), float(F.gated_rms(padded, RATE))
    assert a == pytest.approx(b, rel=0.02)
    assert float(F.gated_rms(4 * x, RATE)) == pytest.approx(4 * a, rel=1e-4)


def test_ltas_finds_the_tone_and_is_level_free():
    f = F.extract(tone(1000, 1.0, 0.2), RATE)
    centres = f["centres"]
    assert abs(centres[int(torch.argmax(f["ltas"]))] - 1000) < 80
    g = F.extract(tone(1000, 1.0, 0.8), RATE)
    assert float((f["ltas"] - g["ltas"]).abs().max()) < 0.1


def test_symmetric_clipping_is_odd_and_hard_clipping_has_more_harmonics():
    soft = F.extract(plucked_levels(220, 2.0), RATE)
    hard = F.extract(plucked_levels(220, 12.0), RATE)
    assert soft["valid"] and hard["valid"]
    assert float(soft["odd_even"]) > 6.0, "a symmetric stage has odd harmonics only"
    assert float(hard["harm"].mean()) > float(soft["harm"].mean()) + 3.0


def test_bias_adds_even_harmonics():
    sym = F.extract(plucked_levels(220, 6.0), RATE)
    asym = F.extract(plucked_levels(220, 6.0, bias=0.5), RATE)
    assert float(asym["odd_even"]) < float(sym["odd_even"]) - 6.0


def test_distortion_rises_with_level():
    f = F.extract(plucked_levels(220, 3.0, levels_db=(-36, -30, -24, -18, -12, -6)), RATE)
    assert float(f["slope"]) > 2.0, "a saturating stage distorts more as the level rises"


def test_crest_of_a_clipped_note_is_below_a_clean_note():
    clean = F.extract(plucked_levels(220, 0.2), RATE)
    clipped = F.extract(plucked_levels(220, 20.0), RATE)
    assert float(clipped["crest"]) < float(clean["crest"]) - 1.0


def test_noise_has_no_sustained_notes_and_says_so():
    noise = torch.from_numpy(np.random.default_rng(1).standard_normal(48000 * 2).astype(np.float32))
    assert F.extract(noise, RATE)["valid"] is False


def test_features_are_differentiable_and_gain_free():
    x = plucked_levels(220, 4.0).clone().requires_grad_(True)
    f = F.extract(x, RATE, 4096, F.LOSS_SPECS, with_decay=False)
    loss = f["harm"].mean() + f["crest"] + f["fizz"] + f["mfcc"].sum() + sum(a.mean() for a in f["ltas_multi"])
    loss.backward()
    assert torch.isfinite(x.grad).all() and float(x.grad.abs().sum()) > 0.0
    a = F.extract(plucked_levels(220, 4.0), RATE)
    b = F.extract(3.0 * plucked_levels(220, 4.0), RATE)
    assert float((a["harm"] - b["harm"]).abs().max()) < 0.05
