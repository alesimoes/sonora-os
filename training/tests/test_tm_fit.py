# SPDX-License-Identifier: GPL-3.0-or-later
"""The loops, on a small synthetic system (CPU, seconds, no kernel): alignment, held-out split,
capture training, warm start, the unpaired fine-tune's keep-the-best rule, cancel and budget."""
import io
import json

import numpy as np
import pytest
import torch

from sonora_train.model import NamLstm
from tonematch import config, gates, losses, paired, unpaired, warm_start
from tonematch.progress import Control, Progress

RATE = 16000.0


def notes(seed, seconds=6.0, rate=RATE):
    """Decaying harmonic notes at random pitches and levels: a stand-in guitar DI."""
    rng = np.random.default_rng(seed)
    n = int(seconds * rate)
    x = np.zeros(n)
    t = np.arange(int(0.6 * rate)) / rate
    pos = 0
    while pos + len(t) < n:
        f0 = 110.0 * 2 ** (rng.integers(0, 24) / 12)
        amp = 10 ** (rng.uniform(-30, -4) / 20)
        note = sum(np.sin(2 * np.pi * f0 * k * t) / k for k in range(1, 6)) * np.exp(-3.0 * t)
        x[pos:pos + len(t)] += amp * note / 2
        pos += int(rng.uniform(0.4, 0.6) * rate)
    return torch.from_numpy(x.astype(np.float32))


def stage(x, drive):
    return torch.tanh(drive * x) / drive ** 0.5


def quiet():
    return Progress(io.StringIO())


def test_align_recovers_the_reamp_delay_and_split_holds_out_the_tail():
    dry = notes(1)
    for lag in (0, 37, -23):
        wet = torch.roll(dry, lag)
        d, w, found = paired.align(dry.numpy(), wet.numpy(), RATE)
        assert found == lag
        assert len(d) == len(w)
        assert torch.allclose(torch.from_numpy(d.copy())[200:-200], torch.from_numpy(w.copy())[200:-200], atol=1e-6)
    (tx, ty), (vx, vy) = paired.split_held_out(dry, dry, 0.8)
    assert len(tx) + len(vx) == len(dry) and len(vx) == pytest.approx(0.2 * len(dry), abs=1)
    assert torch.equal(torch.cat([tx, vx]), dry), "the held-out part is the tail: no overlap, nothing dropped"


def test_mr_stft_and_anchor_schedule():
    x = notes(2)[None, :4096]
    assert float(losses.mr_stft_loss(x, x)) == pytest.approx(0.0, abs=1e-4)
    assert float(losses.mr_stft_loss(x, 0.5 * x)) > 0.1
    w = [losses.anchor_weight(s, 100, 4.0) for s in (0, 50, 100)]
    assert w[0] == 4.0 and w[0] > w[1] > w[2] and w[2] == pytest.approx(0.2)


def test_capture_fit_learns_a_known_stage_and_keeps_the_best_held_out():
    torch.manual_seed(0)
    dry = notes(3, 8.0)
    wet = stage(dry, 6.0)
    (tx, ty), (vx, vy) = paired.split_held_out(dry, wet)
    cfg = dict(config.QUICK_PAIRED, steps=200, eval_every=50, seq=1024, warmup=256, batch=16, eval_chunk=2048,
               lr=0.01, lr_final=0.001, eval_batch=16)
    model = NamLstm(1, 8)
    buf = io.StringIO()
    out = paired.fit_capture(model, (tx, ty), (vx, vy), RATE, cfg, Control(), Progress(buf), good_enough=False)
    assert out["stop"] == "done"
    from sonora_train.trainer import validate
    assert validate(model, vx, vy, RATE, cfg, "cpu") == pytest.approx(out["esr"], rel=1e-4)
    assert out["esr"] < 0.2, f"held-out ESR {out['esr']:.3f} after 200 quick steps"
    rows = [json.loads(line) for line in buf.getvalue().splitlines()]
    assert rows[0]["step"] == 0 and rows[-1]["step"] == 200 and all(r["phase"] == "fitting" for r in rows)


def test_cancel_stops_at_once_and_keeps_the_best_so_far():
    dry = notes(4, 6.0)
    cfg = dict(config.QUICK_PAIRED, eval_chunk=2048, seq=1024, warmup=256, eval_batch=16, batch=8)
    control = Control()
    control.cancelled = True
    model = NamLstm(1, 8)
    before = {k: v.clone() for k, v in model.state_dict().items()}
    (tx, ty), (vx, vy) = paired.split_held_out(dry, stage(dry, 4.0))
    out = paired.fit_capture(model, (tx, ty), (vx, vy), RATE, cfg, control, quiet())
    assert out["stop"] == "cancelled" and out["step"] == 0
    assert all(torch.equal(before[k], v) for k, v in model.state_dict().items())
    assert warm_start.warm_start(model, dry, dry, dict(config.QUICK_UNPAIRED), control, quiet()) == 0


def test_budget_is_the_same_stop():
    clock = [0.0]
    control = Control(budget_s=5.0, clock=lambda: clock[0])
    clock[0] = 6.0
    dry = notes(5, 6.0)
    cfg = dict(config.QUICK_PAIRED, eval_chunk=2048, seq=1024, warmup=256, eval_batch=16, batch=8)
    (tx, ty), (vx, vy) = paired.split_held_out(dry, stage(dry, 4.0))
    out = paired.fit_capture(NamLstm(1, 8), (tx, ty), (vx, vy), RATE, cfg, control, quiet())
    assert out["stop"] == "budget"


def unpaired_cfg():
    return dict(config.QUICK_UNPAIRED, steps=40, warm_steps=40, eval_every=20, batch=3, seq=9216, warmup=512,
                eval_chunk=4096, eval_batch=16, adv_patches=6)


def test_unpaired_fit_never_returns_worse_than_where_it_started_and_reports_progress():
    torch.manual_seed(1)
    di, other = notes(6, 6.0), notes(7, 6.0)
    ref = stage(other, 8.0)            # the reference rig, played from another performance
    teacher = stage(di, 4.0)           # a baseline that is near but not equal
    cfg = unpaired_cfg()
    model = NamLstm(1, 8)
    buf = io.StringIO()
    p = Progress(buf)
    warm_start.warm_start(model, di, teacher, cfg, Control(), p)
    from tonematch.runner import model_output, score_output
    from tonematch import features as F
    ref_hi = F.extract(ref, RATE, 8192)
    start_score, _ = score_output(ref_hi, model_output(model, di, RATE, 4096, 512, 16), RATE, "isolated")
    res = unpaired.finetune(model, di, teacher, ref, RATE, cfg, "isolated", Control(), p, 10.0, False)
    assert res.best_score <= start_score + 1e-9
    assert [h["step"] for h in res.history][:3] == [0, 20, 40]
    lines = [json.loads(line) for line in buf.getvalue().splitlines()]
    assert {l["phase"] for l in lines} == {"warm_start", "fitting"}
    assert all(set(l["scores"]) <= set(gates.UNITS) for l in lines)


def test_unpaired_fit_stops_when_the_start_already_meets_the_gates():
    torch.manual_seed(2)
    di = notes(8, 6.0)
    model = NamLstm(1, 8)
    cfg = unpaired_cfg()
    warm_start.warm_start(model, di, stage(di, 4.0), cfg, Control(), quiet())
    from tonematch import features as F
    from tonematch.runner import model_output
    own = model_output(model, di, RATE, 4096, 512, 16)  # a reference the model reproduces exactly
    assert F.extract(own, RATE)["valid"], "premise: the reference has sustained notes to measure"
    res = unpaired.finetune(model, di, own.clone(), own, RATE, cfg, "mix", Control(), quiet(), 10.0, True)
    assert res.stop == "good_enough" and res.steps_run == 0
    assert gates.passes(res.best_res, "approximate")
