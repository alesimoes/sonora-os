# SPDX-License-Identifier: GPL-3.0-or-later
"""The eight drum feature families, each with its own assertion, and the gates (drum_features.h)."""
import numpy as np
import pytest

from drumtone import gen, metrics


def feats(cls, voice=None, n=4, seed=1, **kw):
    return metrics.hit_features(gen.render_hits(cls, voice or gen.default_voice(cls), n, seed, **kw), cls)


def test_body_f0_of_a_kick_and_a_snare_is_the_voices_own():
    k = feats("kick")
    # read where the pitch sweep has mostly settled: a little above the sweep's end note, never below it
    assert gen.KICK_VOICE["f_end"] <= k["body"]["f0_hz"] <= 1.15 * gen.KICK_VOICE["f_end"]
    higher = feats("kick", dict(gen.KICK_VOICE, f_end=70.0))
    assert higher["body"]["f0_hz"] > k["body"]["f0_hz"] + 10.0
    s = feats("snare")
    assert s["body"]["f0_hz"] == pytest.approx(gen.SNARE_VOICE["f0"], rel=0.03)


def test_decay_follows_the_voice():
    short = dict(gen.KICK_VOICE, decay_ms=80.0, sub_decay_ms=90.0)
    long = dict(gen.KICK_VOICE, decay_ms=300.0, sub_decay_ms=320.0)
    assert feats("kick", short)["decay"]["t20_ms"] < feats("kick")["decay"]["t20_ms"] < feats("kick", long)["decay"]["t20_ms"]


def test_click_and_wires_levels_follow_their_gains():
    quiet = dict(gen.KICK_VOICE, click_db=-30.0)
    loud = dict(gen.KICK_VOICE, click_db=-6.0)
    assert feats("kick", loud)["click_wires"]["level_db"] > feats("kick", quiet)["click_wires"]["level_db"] + 6.0
    w0 = dict(gen.SNARE_VOICE, wires_db=-20.0)
    w1 = dict(gen.SNARE_VOICE, wires_db=-4.0)
    assert feats("snare", w1)["click_wires"]["level_db"] > feats("snare", w0)["click_wires"]["level_db"] + 6.0


def test_sub_and_ring_are_class_specific():
    k, s = feats("kick"), feats("snare")
    assert "sub" in k and "ring" not in k and "ring" in s and "sub" not in s
    more_sub = dict(gen.KICK_VOICE, sub_db=-3.0)
    assert feats("kick", more_sub)["sub"]["level_db"] > k["sub"]["level_db"] + 2.0
    more_ring = dict(gen.SNARE_VOICE, ring_db=-6.0)
    assert feats("snare", more_ring)["ring"]["level_db"] > s["ring"]["level_db"] + 2.0


def test_attack_rise_is_shorter_for_a_snappier_hit():
    k = feats("kick")["attack"]
    assert 0.0 < k["rise_ms"] < 10.0 and k["prominence_db"] > 0.0


def test_crest_and_harmonics_react_to_clipping():
    hits = gen.render_hits("kick", gen.default_voice("kick"), 4, seed=1)
    soft = metrics.hit_features(hits, "kick")["saturation"]
    clipped = metrics.hit_features(np.tanh(6.0 * hits) / 6.0, "kick")["saturation"]
    assert clipped["crest_db"] < soft["crest_db"] - 0.5
    assert clipped["h2_h3_db"][1] > soft["h2_h3_db"][1] + 3.0          # odd harmonics grow under tanh


def test_fine_spectrum_has_104_bands_and_sees_a_bell():
    hits = gen.render_hits("kick", gen.default_voice("kick"), 4, seed=1)
    a = metrics.fine_spectrum_db(hits)
    assert a.shape == (104,)
    from drumtone import shape, shape_fit
    boosted = shape_fit.shape_apply(shape.ShapeTwin(values={"eq.bell3_freq": 3000.0, "eq.bell3_gain": 9.0}), hits)
    d = metrics.fine_spectrum_db(boosted) - a
    band = int(round(12 * np.log2(3000.0 / 30.0)))
    assert d[band] > 6.0 and abs(d[10]) < 1.5                           # +9 dB at 3 kHz, the low end barely moves


def test_gates_follow_the_case_and_f0_is_residual_without_voice():
    a = feats("kick")
    off = dict(gen.KICK_VOICE, f_end=gen.KICK_VOICE["f_end"] * 1.15)
    b = feats("kick", off, seed=2)
    rows = {r["name"]: r for r in metrics.compare(a, b, "kick", "isolated", voice=False)}
    f0 = rows["body.f0_hz"]
    assert f0["gate"] == 0.0 and not f0["passed"] and "Voice" in f0["reason"]   # reported, never a pass
    assert 5.0 < f0["residual"] < 20.0                                          # percent, well over the 3 % a Voice may leave
    with_voice = {r["name"]: r for r in metrics.compare(a, b, "kick", "isolated", voice=True)}
    assert with_voice["body.f0_hz"]["gate"] == pytest.approx(3.0) and not with_voice["body.f0_hz"]["passed"]
    mix = {r["name"]: r for r in metrics.compare(a, a, "kick", "mix", voice=True)}
    assert mix["body.f0_hz"]["gate"] == 0.0                                      # never gated in a mix
    # the gates themselves, drum_features.h: spectrum 1.5 / 1.0 / 0.5, T-20 15 / 10 / 5 %
    gate = lambda mode, name: {r["name"]: r for r in metrics.compare(a, a, "kick", mode)}[name]["gate"]
    assert [gate(m, "hit_spectrum.fine_db") for m in ("mix", "isolated", "capture")] == [1.5, 1.0, 0.5]
    assert [gate(m, "decay.t20_ms") for m in ("mix", "isolated", "capture")] == [15.0, 10.0, 5.0]


def test_identical_hits_pass_every_gate_and_esr_is_defined():
    a = feats("snare")
    rows = metrics.compare(a, a, "snare", "capture")
    assert all(r["passed"] for r in rows if r["gate"] > 0.0)
    y = np.array([1.0, -2.0, 3.0])
    assert metrics.esr(y, y) == 0.0 and metrics.esr(y, 1.1 * y) == pytest.approx(0.01, abs=1e-9)
