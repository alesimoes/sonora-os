# SPDX-License-Identifier: GPL-3.0-or-later
"""Known truth for the Shape fit (plan §7): hits made by a chain of known parameters, fitted back.

Case C (the raw hits and their print): the fit must reach the plan's Exact-capture gates on held-out
hits - ESR <= 0.03 and every gated feature row (spectrum 0.5 dB, attack 0.5 ms, T-20 5 %...). One-factor
tests: only the saturator, or only one EQ band, differs between the raw hits and the print; the fit must
find that factor and leave the other stages near neutral. Each test runs one fit of 30-60 iterations
(CPU, tens of seconds).
"""
import numpy as np
import pytest
import torch

from drumfix import TRUTH_KICK, apply_chain, owner_voice
from drumtone import gen, hits as hits_mod, metrics, shape, shape_fit

torch.set_num_threads(4)
NEUTRAL = {"gate.threshold": -80.0}


def fit_capture(cls, truth, iters, seed=5, n=10):
    raw = gen.render_hits(cls, owner_voice(cls), n, seed=seed)
    printed = apply_chain(truth, raw)
    train, held = hits_mod.split_hits(n)
    twin, info = shape_fit.fit_shape(raw[train], "capture", target=printed[train], iters=iters, good_enough=False)
    return twin, info, raw, printed, held


def test_case_c_kick_reaches_the_exact_capture_gates():
    twin, info, raw, printed, held = fit_capture("kick", TRUTH_KICK, 60)
    got = shape_fit.shape_apply(twin, raw[held])
    esr = metrics.esr(printed[held], got)
    assert esr <= 0.03, f"held-out ESR {esr:.4f} over the 0.03 gate"
    rows = metrics.compare(metrics.hit_features(printed[held], "kick"), metrics.hit_features(got, "kick"), "kick",
                           "capture")
    missed = [(r["name"], round(r["residual"], 3), r["gate"]) for r in rows if r["gate"] > 0 and not r["passed"]]
    assert missed == [], f"feature gates missed: {missed}"
    assert info["best_loss"] < 0.2 * info["start_loss"]


TRUTH_SNARE = {
    "gate.threshold": -35.0, "gate.range": -24.0, "gate.release": 70.0, "transient.attack": 5.0,
    "transient.sustain": 2.0, "compressor.threshold": -16.0, "compressor.ratio": 3.0, "compressor.attack": 5.0,
    "compressor.release": 100.0, "saturator.drive": 8.0, "eq.bell1_freq": 200.0, "eq.bell1_gain": 3.0,
    "eq.bell2_freq": 450.0, "eq.bell2_gain": -4.0, "eq.bell3_freq": 5000.0, "eq.bell3_gain": 4.0,
    "eq.bell4_freq": 10000.0, "eq.bell4_gain": 0.0}


def test_case_c_snare_reaches_the_exact_capture_gates():
    twin, info, raw, printed, held = fit_capture("snare", TRUTH_SNARE, 60)
    got = shape_fit.shape_apply(twin, raw[held])
    esr = metrics.esr(printed[held], got)
    assert esr <= 0.03, f"held-out ESR {esr:.4f} over the 0.03 gate"
    rows = metrics.compare(metrics.hit_features(printed[held], "snare"), metrics.hit_features(got, "snare"), "snare",
                           "capture")
    missed = [(r["name"], round(r["residual"], 3), r["gate"]) for r in rows if r["gate"] > 0 and not r["passed"]]
    assert missed == [], f"feature gates missed: {missed}"


def test_one_factor_only_the_saturator_moves_when_only_the_saturator_differs():
    twin, _, raw, printed, held = fit_capture("kick", {"saturator.drive": 12.0}, 40)
    v = twin.values()
    assert v["saturator.drive"] == pytest.approx(12.0, abs=1.5)
    assert all(abs(v[f"eq.bell{b}_gain"]) < 1.0 for b in range(1, 5)), "an EQ band moved for a saturator-only truth"
    assert abs(v["transient.attack"]) < 2.0 and abs(v["transient.sustain"]) < 2.0
    assert v["compressor.ratio"] < 1.5 and v["gate.threshold"] <= -80.0


def test_one_factor_only_the_eq_band_moves_when_only_an_eq_band_differs():
    truth = {"eq.bell3_freq": 3000.0, "eq.bell3_gain": 6.0}
    twin, _, raw, printed, held = fit_capture("kick", truth, 40)
    got = shape_fit.shape_apply(twin, raw)
    d = metrics.fine_spectrum_db(got) - metrics.fine_spectrum_db(raw)
    want = metrics.fine_spectrum_db(printed) - metrics.fine_spectrum_db(raw)
    band = int(round(12 * np.log2(3000.0 / 30.0)))
    assert d[band] == pytest.approx(want[band], abs=1.0)                   # the +6 dB landed where it was
    v = twin.values()
    assert v["saturator.drive"] < 3.0 and v["compressor.ratio"] < 1.5 and abs(v["transient.attack"]) < 2.0


def test_unpaired_fit_matches_the_reference_distribution_better_than_the_start():
    """Mode S: owner and reference are the same voice, different hits, never the same waveforms."""
    from drumtone import losses
    raw = gen.render_hits("kick", gen.default_voice("kick"), 8, seed=11)
    ref = apply_chain(TRUTH_KICK, gen.render_hits("kick", gen.default_voice("kick"), 8, seed=12))
    twin, info = shape_fit.fit_shape(raw, "isolated", ref=ref, iters=40, good_enough=False)
    assert info["best_loss"] < 0.5 * info["start_loss"]
    got = shape_fit.shape_apply(twin, raw)
    rows = metrics.compare(metrics.hit_features(ref, "kick"), metrics.hit_features(got, "kick"), "kick", "isolated")
    worst = {r["name"]: round(r["residual"], 2) for r in rows if r["gate"] > 0 and not r["passed"]}
    # Not every Matched gate is promised from a single fit of 40 iterations; the ones Shape moves directly are.
    for name in ("attack.prominence_db", "body.level_db", "click_wires.level_db", "saturation.crest_db"):
        assert name not in worst, f"{name} missed its S gate: {worst}"


def test_the_fit_is_seeded():
    raw = gen.render_hits("kick", gen.default_voice("kick"), 6, seed=3)
    printed = apply_chain({"saturator.drive": 9.0}, raw)
    a, _ = shape_fit.fit_shape(raw, "capture", target=printed, iters=5, good_enough=False)
    b, _ = shape_fit.fit_shape(raw, "capture", target=printed, iters=5, good_enough=False)
    assert a.values() == b.values()
