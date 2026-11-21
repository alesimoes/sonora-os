# SPDX-License-Identifier: GPL-3.0-or-later
"""The differentiable twins against the sample-by-sample port of the natives (native_ref.py).

Held to 1e-9 on a decaying drum-like signal: the chunked scan must be the same recursion the C++
runs, not an approximation of it. Then: every Shape parameter carries a gradient, and the matched
bell has the gain at f0 and unity at DC the Vicanek design promises.
"""
import numpy as np
import pytest
import torch

from drumtone import native_ref as ref
from drumtone import twin_stages as st

RATE = 48000


def hit(n=7200, seed=1):
    t = np.arange(n) / RATE
    rng = np.random.default_rng(seed)
    x = np.exp(-t / 0.05) * np.sin(2 * np.pi * 70 * t) * 0.5 + np.exp(-t / 0.01) * rng.standard_normal(n) * 0.2
    x[:240] = 0.0
    return x


def T(v):
    return torch.tensor(float(v), dtype=torch.float64, requires_grad=True)


X = torch.from_numpy(np.stack([hit(), 0.4 * hit(seed=2)]))


def close(a, b, tol=1e-9):
    assert np.max(np.abs(np.asarray(a) - np.asarray(b))) < tol


def test_compressor_equals_the_port():
    got = st.compressor(X, T(-20), T(4), T(1), T(80), RATE)
    close(got[0].detach().numpy(), ref.compressor(X[0].numpy(), -20, 4, 1, 80, RATE))


def test_transient_equals_the_port():
    got = st.transient(X, T(8), T(-6), RATE)
    close(got[0].detach().numpy(), ref.transient(X[0].numpy(), 8, -6, RATE))


def test_gate_equals_the_port():
    got = st.gate(X, -30.0, T(-40), T(60), RATE)
    close(got[0].detach().numpy(), ref.gate(X[0].numpy(), -30, -40, 60, RATE))
    assert float(got[0, 100:300].detach().abs().max()) < float(X[0, 100:300].abs().max())  # it closed somewhere


def test_saturator_equals_the_port():
    close(st.saturator(X, T(12), RATE)[0].detach().numpy(), ref.saturator(X[0].numpy(), 12, RATE))


@pytest.mark.parametrize("freq,gain", [(100.0, 9.0), (3000.0, -7.0), (60.0, 15.0)])
def test_eq_bell_equals_a_direct_form_biquad(freq, gain):
    b, a = ref.bell_coeffs(freq, gain, RATE)
    got = st.eq(X, [T(freq)], [T(gain)], RATE)
    close(got[0].detach().numpy(), ref.biquad(X[0].numpy(), b, a), 1e-7)


@pytest.mark.parametrize("gain", [12.0, -12.0])
def test_bell_design_is_matched_at_f0_and_unity_at_dc(gain):
    h = st.bell_response(T(1000.0), T(gain), RATE, 4097)
    w0 = int(round(1000.0 / (RATE / 2) * 4096))
    assert abs(20 * np.log10(abs(h[0].item()))) < 1e-6          # unity at DC
    assert abs(20 * np.log10(abs(h[w0].item())) - gain) < 0.05  # the set gain at f0
    assert abs(20 * np.log10(abs(h[-1].item()))) < 0.6          # and near unity at Nyquist (matched, not cramped)


def test_every_shape_parameter_has_a_gradient():
    from drumtone.shape import KEYS, ShapeTwin
    twin = ShapeTwin(values={"gate.threshold": -25.0, "gate.range": -30.0, "compressor.threshold": -20.0,
                             "compressor.ratio": 3.0, "saturator.drive": 6.0, "transient.attack": 3.0,
                             "transient.sustain": -2.0})
    y = twin(X)
    (y ** 2).sum().backward()
    dead = [k for k in KEYS if k != "gate.threshold" and
            (twin.u[k.replace(".", "__")].grad is None or float(twin.u[k.replace(".", "__")].grad) == 0.0)]
    assert dead == [], f"no gradient reaches {dead}"


def test_at_the_defaults_gate_eq_transient_and_compressor_are_transparent():
    """The only thing a default Shape does is the saturator (tanh and its 5 Hz DC blocker, which are
    the native's own colour at 0 dB drive): the other four stages are the identity."""
    from drumtone.shape import ShapeTwin
    y = ShapeTwin()(X).detach()
    only_sat = st.saturator(X, torch.tensor(0.0, dtype=torch.float64), RATE)
    err = float(((y - only_sat) ** 2).sum() / (only_sat ** 2).sum())
    assert err < 1e-4, f"a default Shape stage is not transparent: ESR {err:.2e} against the saturator alone"
