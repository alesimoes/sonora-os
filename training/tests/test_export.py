# SPDX-License-Identifier: GPL-3.0-or-later
"""Export parity (ADR-0321 §7): a `.nam` the trainer writes computes, in the
C++ kernel the product runs, what PyTorch computes: max abs diff <= 1e-5.

Run by `tools/train.sh test`, never by CI. NEURAL_RENDER must point at the
built neural-render binary (tools/train.sh finds it).
"""
import json
import os

import numpy as np
import pytest
import torch

from sonora_train import parity
from sonora_train.model import NamLstm, flatten_weights, load_flat, weight_count
from sonora_train.nam_io import export_nam, read_nam
from sonora_train.wavio import read_wav

RATE = 48000.0
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))


def signal(seconds=1.0, seed=3):
    """Noise and decaying tones at levels up to +6 dBFS: the saturated and the linear range."""
    rng = np.random.default_rng(seed)
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    x = 0.5 * rng.standard_normal(n) * np.exp(-3 * t) + 0.8 * np.sin(2 * np.pi * 220 * t) * (t > 0.4)
    return np.clip(x, -2.0, 2.0).astype(np.float32)


def strong_model(layers, hidden, seed):
    torch.manual_seed(seed)
    m = NamLstm(layers, hidden)
    with torch.no_grad():
        for p in m.lstm.parameters():
            p.mul_(3.0)  # drives the gates well into their curved region; the head keeps the output near 1
    return m


@pytest.fixture(scope="module")
def render_bin():
    path = os.environ.get("NEURAL_RENDER")
    assert path and os.path.exists(path), "NEURAL_RENDER must point at the built neural-render"
    return path


@pytest.mark.parametrize("layers,hidden", [(1, 16), (2, 8), (1, 24)])
@pytest.mark.parametrize("generic", [True, False])
def test_random_export_matches_kernel(tmp_path, render_bin, layers, hidden, generic):
    model = strong_model(layers, hidden, seed=layers * 100 + hidden)
    path = str(tmp_path / "m.nam")
    export_nam(model, path, RATE, "parity test")
    diff, a, b = parity.max_abs_diff(path, signal(), RATE, render_bin, generic)
    assert np.max(np.abs(a)) > 0.05, "the test signal must make the network answer"
    assert diff <= parity.LIMIT, f"max abs diff {diff:.3e}"


def test_weight_layout_is_the_kernels(tmp_path):
    for layers, hidden in [(1, 16), (2, 8), (3, 4)]:
        m = strong_model(layers, hidden, 1)
        flat = flatten_weights(m)
        assert flat.size == weight_count(layers, hidden)
        back = NamLstm(layers, hidden)
        load_flat(back, flat)
        assert np.array_equal(flatten_weights(back), flat)
    # the 1x16 count the C++ reader and the committed test file agree on
    with open(os.path.join(REPO, "plugins/native/ampcab/tests/data/lstm_1x16.nam"), encoding="utf-8") as f:
        assert len(json.load(f)["weights"]) == weight_count(1, 16)


def test_file_roundtrip_is_bit_exact(tmp_path):
    m = strong_model(1, 16, 9)
    path = str(tmp_path / "m.nam")
    export_nam(m, path, RATE, "round trip")
    again, rate = read_nam(path)
    assert rate == RATE
    assert np.array_equal(flatten_weights(again), flatten_weights(m))


def test_weights_over_the_git_limit_are_refused(tmp_path):
    big = strong_model(3, 96, 1)  # 3 x 4 x 96 x 192 floats is far over 2 MB as text
    with pytest.raises(ValueError, match="2 MB"):
        export_nam(big, str(tmp_path / "big.nam"), RATE, "too big")
    assert not os.path.exists(tmp_path / "big.nam")


def test_shipped_capture_matches_kernel_on_the_fixture(render_bin):
    nam = os.path.join(REPO, "plugins/native/ampcab/captures/sonora-tube-drive.nam")
    fixture = os.path.join(HERE, "fixtures", "parity_in.wav")
    assert os.path.exists(nam), "the shipped capture is missing"
    x, rate = read_wav(fixture)
    assert len(x) >= int(1.0 * rate)
    for generic in (True, False):
        diff, a, _ = parity.max_abs_diff(nam, x, rate, render_bin, generic)
        assert np.max(np.abs(a)) > 0.1
        assert diff <= parity.LIMIT, f"max abs diff {diff:.3e}"
