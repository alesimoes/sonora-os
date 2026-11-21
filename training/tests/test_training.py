# SPDX-License-Identifier: GPL-3.0-or-later
"""The loss, the WAV reader and a short real training run (CPU, seconds)."""
import numpy as np
import pytest
import torch

from sonora_train.dataset import eval_windows
from sonora_train.losses import esr, pre_emphasis
from sonora_train.model import NamLstm
from sonora_train.trainer import train, validate
from sonora_train.wavio import read_wav, write_wav


def test_esr_definition():
    y = torch.tensor([1.0, -2.0, 3.0])
    assert float(esr(y, y)) == 0.0
    assert float(esr(y, torch.zeros(3))) == pytest.approx(1.0, abs=1e-9)
    assert float(esr(y, 1.1 * y)) == pytest.approx(0.01, abs=1e-6)
    assert float(pre_emphasis(torch.tensor([1.0, 1.0, 1.0]), 0.85)[0]) == pytest.approx(0.15)


def test_wav_roundtrip_and_refusals(tmp_path):
    x = np.linspace(-1, 1, 1000).astype(np.float32)
    p = str(tmp_path / "a.wav")
    write_wav(p, x, 48000)
    y, rate = read_wav(p)
    assert rate == 48000 and np.array_equal(x, y)
    (tmp_path / "bad.wav").write_bytes(b"not a wav file at all")
    with pytest.raises(ValueError):
        read_wav(str(tmp_path / "bad.wav"))


def test_eval_windows_cover_the_signal_once():
    x = torch.arange(1.0, 101.0)
    xw, yw = eval_windows(x, x, chunk=30, warm=10)
    assert xw.shape == (4, 40)
    assert torch.equal(xw[:, 10:].reshape(-1)[:100], x)
    assert float(xw[:, 10:].reshape(-1)[100:].sum()) == 0.0  # the padding is silence


def test_training_learns_a_saturating_stage():
    """A 1x8 LSTM learns tanh(3x) on noise bursts in a few epochs: ESR falls well under 0.1."""
    torch.manual_seed(0)
    n = 8000 * 8
    t = torch.arange(n) / 8000.0
    x = 0.4 * torch.sin(2 * np.pi * 180 * t) * torch.sin(2 * np.pi * 0.7 * t).abs() + 0.2 * torch.randn(n) * 0.3
    y = torch.tanh(3.0 * x) / 3.0
    cfg = {"epochs": 12, "batch": 16, "seq": 512, "warmup": 128, "lr": 0.01, "lr_final": 0.001, "preemph": 0.85,
           "weight_pre": 0.0, "weight_plain": 1.0, "clip": 5.0, "eval_chunk": 2048, "eval_batch": 16,
           "epoch_fraction": 0.4}
    model = NamLstm(1, 8)
    before = validate(model, x, y, 8000.0, cfg, "cpu")
    result = train(model, (x, y, 8000.0), (x, y, 8000.0), cfg, "cpu", log=lambda *_: None, seed=1)
    after = validate(model, x, y, 8000.0, cfg, "cpu")
    assert before > 0.5
    assert after == pytest.approx(result["best_val_esr"], rel=1e-4)
    assert after < 0.1, f"ESR {after:.4f} after training"
