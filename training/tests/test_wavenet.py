# SPDX-License-Identifier: GPL-3.0-or-later
"""The feather WaveNet: weight layout, causality, `.nam` round trip (0.5 and 0.6) and parity with the C++ kernel.

The kernel parity test runs only where neural-render is built (NEURAL_RENDER, or a build*/ tree);
without it the test reports why it did not run, and that parity is then listed as unverified.
"""
import json
import os

import numpy as np
import pytest
import torch

from drumtone import timbre_fit, wavenet, verify
from drumtone.common import RATE
from sonora_train.wavio import read_wav, write_wav


def small(seed=0):
    return timbre_fit.new_net(wavenet.NANO, seed)


def test_feather_is_the_3026_weight_net_the_kernel_test_data_uses():
    net = timbre_fit.new_net(wavenet.FEATHER)
    assert wavenet.weight_count(net.arrays) == 3026 and wavenet.flatten_weights(net).size == 3026
    assert net.rf == 4092


def test_output_does_not_depend_on_the_future():
    net = small()
    x = torch.randn(1, 2000) * 0.3
    y0 = net(x).detach()
    x2 = x.clone()
    x2[0, 1500:] += 1.0
    y1 = net(x2).detach()
    assert torch.equal(y0[0, :1500], y1[0, :1500]) and not torch.equal(y0[0, 1500:], y1[0, 1500:])


def test_silence_gives_the_steady_output_everywhere():
    net = small(1)
    y = net(torch.zeros(1, 600)).detach()[0]
    assert float((y - y[0]).abs().max()) < 1e-6    # the prewarmed state: no start-up transient


@pytest.mark.parametrize("version", ["0.5.4", "0.6.0"])
def test_nam_round_trip_is_bit_exact(tmp_path, version):
    net = small(2)
    path = str(tmp_path / "m.nam")
    wavenet.export_nam(net, path, RATE, "t", version=version)
    back, rate = wavenet.read_nam(path)
    assert rate == RATE
    x = torch.randn(1, 1500) * 0.2
    assert torch.equal(net(x), back(x))
    doc = json.load(open(path))
    assert doc["version"] == version and doc["architecture"] == "WaveNet" and len(doc["weights"]) == wavenet.weight_count(net.arrays)


def test_a_file_over_2_mb_is_refused(tmp_path, monkeypatch):
    monkeypatch.setattr(wavenet, "MAX_BYTES", 1000)
    with pytest.raises(ValueError, match="2 MB"):
        wavenet.export_nam(small(), str(tmp_path / "big.nam"), RATE, "t")


def test_a_wrong_weight_count_is_refused():
    with pytest.raises(ValueError, match="needs"):
        wavenet.load_flat(small(), np.zeros(10, dtype=np.float32))


@pytest.mark.parametrize("arrays,name", [(wavenet.NANO, "nano"), (wavenet.FEATHER, "feather")])
def test_parity_with_the_cpp_kernel(tmp_path, arrays, name):
    binary = verify.render_binary()
    if binary is None:
        pytest.skip("neural-render is not built here (set NEURAL_RENDER): kernel parity not verified")
    net = timbre_fit.new_net(arrays, 3)
    path = str(tmp_path / f"{name}.nam")
    wavenet.export_nam(net, path, RATE, "t")
    rng = np.random.default_rng(0)
    x = (0.3 * rng.standard_normal(RATE)).astype(np.float32)
    x[:2000] = 0.0
    a = str(tmp_path / "in.wav")
    write_wav(a, x, RATE)
    k = verify.kernel_hits(binary, path, x[None, :].astype(np.float64))[0]
    t = net(torch.from_numpy(x)[None, :]).detach().numpy()[0]
    assert np.max(np.abs(k - t)) <= 1e-4, f"{name}: PyTorch vs the C++ kernel {np.max(np.abs(k - t)):.2e}"
