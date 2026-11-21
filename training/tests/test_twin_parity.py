# SPDX-License-Identifier: GPL-3.0-or-later
"""The Shape twin against our own C++ natives (plan §7 "Parity": feature distance below tolerance / 4).

`neural-render chain` runs gate -> EQ -> transient -> compressor -> saturator exactly as the plugins do
(each stage latency-compensated). The twin is a training tool, so the bar is the plan's: each gated
feature of the twin's hits must be within a quarter of the Matched gate of the C++ hits'; a twin that
drifts further fails here before it can mislead a fit. Needs a neural-render with the `chain` command;
without one the test says so and the parity is listed as unverified.
"""
import numpy as np
import pytest
import torch

from drumfix import TRUTH_KICK, owner_voice
from drumtone import gen, metrics, shape, shape_fit, verify

CHAINS = {
    "kick": TRUTH_KICK,
    "saturator only": {"saturator.drive": 12.0},
    "dynamics only": {"transient.attack": 8.0, "transient.sustain": -6.0, "compressor.threshold": -24.0,
                      "compressor.ratio": 6.0, "compressor.attack": 3.0, "compressor.release": 80.0},
    "eq only": {"eq.bell1_freq": 55.0, "eq.bell1_gain": 7.0, "eq.bell3_freq": 4000.0, "eq.bell3_gain": -6.0},
}


@pytest.fixture(scope="module")
def binary():
    b = verify.render_binary()
    if b is None or not verify.chain_supported(b):
        pytest.skip("this neural-render has no `chain` command (or is not built): twin-vs-C++ parity not verified")
    return b


@pytest.mark.parametrize("name", sorted(CHAINS))
def test_twin_features_are_within_a_quarter_of_the_matched_gate_of_the_cpp_chain(binary, name):
    torch.set_num_threads(2)
    hits = gen.render_hits("kick", owner_voice("kick"), 4, seed=21)
    values = shape.ShapeTwin(values=CHAINS[name]).values()
    cpp = verify.chain_hits(binary, shape.chain_json(values), hits)
    twin = shape_fit.shape_apply(shape.ShapeTwin(values=values), hits)
    rows = metrics.compare(metrics.hit_features(cpp, "kick"), metrics.hit_features(twin, "kick"), "kick", "isolated")
    over = [(r["name"], round(r["residual"], 3), r["gate"] / 4) for r in rows
            if r["gate"] > 0 and r["residual"] > r["gate"] / 4]
    assert over == [], f"{name}: twin drifts from the C++ chain beyond gate/4: {over}"
    assert metrics.esr(cpp, twin) < 0.02, f"{name}: waveform ESR {metrics.esr(cpp, twin):.4f}"
