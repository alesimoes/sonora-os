# SPDX-License-Identifier: GPL-3.0-or-later
"""Residuals, gates, tiers, the report rows and the never-worse rule (no kernel needed)."""
import math

import pytest
import torch

from tonematch import gates, verify


def bundle(offset=0.0, harm=0.0):
    lt = torch.linspace(-60.0, -80.0, 83)
    return {"ltas": lt + offset, "mfcc": torch.zeros(12), "crest": torch.tensor(12.0), "fizz": torch.tensor(-20.0),
            "decay": 30.0, "valid": True, "harm": torch.full((6,), -10.0) + harm, "odd_even": torch.tensor(5.0),
            "slope": torch.tensor(2.0)}


def test_identical_bundles_reach_the_modes_ceiling_and_a_miss_drops_a_tier():
    res = gates.residuals(bundle(), bundle())
    assert gates.tier_reached(res, "isolated") == "matched"
    assert gates.tier_reached(res, "mix") == "approximate"
    off = gates.residuals(bundle(), bundle(offset=1.2))  # spectrum 1.2 dB: over matched (1.0), inside approximate (1.5)
    assert gates.tier_reached(off, "isolated") == "approximate"
    way_off = gates.residuals(bundle(), bundle(offset=3.0))
    assert gates.tier_reached(way_off, "isolated") == "not_reached"


def test_exact_needs_a_measured_esr():
    res = gates.residuals(bundle(), bundle())
    assert gates.tier_reached(res, "capture") == "matched", "no ESR measured: the tier drops, never 'exact'"
    assert gates.tier_reached(dict(res, esr=0.01), "capture") == "exact"
    assert gates.tier_reached(dict(res, esr=0.05), "capture") == "matched"


def test_unmeasurable_harmonics_fail_with_a_reason_instead_of_passing():
    b = bundle()
    b["valid"] = False
    res = gates.residuals(bundle(), b)
    assert res["h2"] is None
    assert gates.tier_reached(res, "isolated") == "not_reached"
    rows = {r["name"]: r for r in gates.feature_rows(res, "isolated")}
    assert rows["h2"]["passed"] is False and "not measurable" in rows["h2"]["reason"]


def test_score_is_mean_residual_over_gate_and_lower_is_better():
    close = gates.score(gates.residuals(bundle(), bundle(offset=0.2)), "matched")
    far = gates.score(gates.residuals(bundle(), bundle(offset=2.0)), "matched")
    assert 0.0 <= close < far
    on_gate = {"spectrum": 1.0, "crest": 1.0}
    assert gates.score(on_gate, "matched") == pytest.approx(1.0)
    assert math.isinf(gates.score({}, "matched"))


def test_rows_name_the_failed_feature_in_words():
    rows = gates.feature_rows(gates.residuals(bundle(), bundle(offset=2.5)), "isolated")
    spectrum = next(r for r in rows if r["name"] == "spectrum")
    assert not spectrum["passed"] and spectrum["reason"].startswith("Spectrum: residual 2.50 dB")
    assert all(set(r) == {"name", "unit", "residual", "gate", "passed", "reason"} for r in rows)


def test_never_worse_than_the_chain():
    assert verify.choose(0.8, 1.0) == "neural"
    assert verify.choose(1.0, 1.0) == "chain"      # a tie keeps the chain: the network must earn its place
    assert verify.choose(0.999, 1.0) == "chain"    # inside the margin
    assert verify.choose(1.2, 1.0) == "chain"
    assert verify.choose(float("nan"), 1.0) == "chain"
    assert verify.choose(float("inf"), 1.0) == "chain"
