# SPDX-License-Identifier: GPL-3.0-or-later
"""The predictor trainer's parts that need no render: the rows a profile row
is trained on, the ONNX file's bytes against the same arithmetic, the run's
hash, and the gate's decision (which no report can talk its way past)."""
import json

import numpy as np
import pytest

from predictor import card, config, data, gate, onnx_write

DIMS = ["0:eq.bell1_gain", "0:eq.bell3_gain", "1:saturator.drive", "2:eq.bell1_freq", "2:eq.bell1_gain"]


def test_profile_rows_take_the_last_step_and_mark_unsearched_rows():
    rows = ["saturator.drive", "amp.input", "eq.bell1_freq", "eq.bell1_gain", "eq.bell3_gain"]
    assert data.profile_rows(rows, DIMS) == [2, -1, 3, 4, 1]


def test_settings_seed_differs_by_clip():
    assert data.settings_seed(7, 1) != data.settings_seed(7, 2)
    job = data.job_for({"class": "guitar", "data": {"clip_seconds": 3.0}}, 5, 10, 7)
    assert job["measure"] == "reference" and job["source"]["seed"] == 5 and job["count"] == 10


def _weights(n=6, h=4, p=3, floor=-3.0):
    rng = np.random.default_rng(1)
    f = lambda *s: rng.standard_normal(s).astype(np.float32)
    return (f(n), np.abs(f(n)) + 0.5, [(f(n, h), f(h))], (f(h, p), f(p)), (f(h, p), f(p)), floor)


def _fields(blob):
    """Top-level protobuf fields of a message: [(field, wire type, payload)]."""
    out, at = [], 0
    def varint():
        nonlocal at
        v = shift = 0
        while True:
            b = blob[at]; at += 1
            v |= (b & 0x7F) << shift; shift += 7
            if b < 0x80:
                return v
    while at < len(blob):
        key = varint()
        if key & 7 == 0:
            out.append((key >> 3, 0, varint()))
        else:
            n = varint()
            out.append((key >> 3, 2, blob[at:at + n])); at += n
    return out


def test_onnx_file_is_the_graph_the_runtime_expects():
    w = _weights()
    blob = onnx_write.encode(*w, producer="t")
    model = dict((f, v) for f, _, v in _fields(blob))
    assert model[1] == onnx_write.IR_VERSION
    graph = _fields(model[7])
    ops = [dict((f, v) for f, _, v in _fields(v))[4].decode() for f, _, v in graph if f == 1]
    assert ops == ["Sub", "Mul", "Gemm", "Relu", "Gemm", "Sigmoid", "Gemm", "Softplus", "Neg", "Max", "Concat"]
    names = {dict((f, v) for f, _, v in _fields(v))[8].decode() for f, _, v in graph if f == 5}
    assert {"mean", "inv_std", "floor", "w1", "b1", "w_mu", "b_mu", "w_sigma", "b_sigma"} == names
    assert [dict((f, v) for f, _, v in _fields(v))[1] for f, _, v in graph if f == 11] == [b"features"]
    assert [dict((f, v) for f, _, v in _fields(v))[1] for f, _, v in graph if f == 12] == [b"prediction"]
    # Same weights, same bytes.
    assert blob == onnx_write.encode(*w, producer="t")


def test_reference_forward_keeps_the_contract_ranges():
    w = _weights()
    y = onnx_write.reference_forward(np.random.default_rng(2).standard_normal((50, 6)).astype(np.float32) * 30, *w)
    mu, log_sigma = y[:, :3], y[:, 3:]
    assert y.shape == (50, 6) and np.isfinite(y).all()
    assert (mu >= 0).all() and (mu <= 1).all()
    # exp(log_sigma) is the search's step: in (0, 1], never under the floor.
    assert (log_sigma <= 0).all() and (log_sigma >= -3.0).all()


def test_config_hash_ignores_where_the_file_is(tmp_path):
    cfg = json.loads((config.TRAIN_DIR / "configs" / "predictor_guitar.json").read_text())
    a = tmp_path / "a.json"
    a.write_text(json.dumps(cfg))
    b = tmp_path / "b.json"
    b.write_text(json.dumps(cfg, indent=3, sort_keys=True))
    assert config.config_sha256(config.load(a)) == config.config_sha256(config.load(b))
    cfg["seed"] += 1
    a.write_text(json.dumps(cfg))
    assert config.config_sha256(config.load(a)) != config.config_sha256(config.load(b))
    assert len(config.load(b)["profile_rows"]) == 14


def _row(off, warm, used=True, reach=5):
    def t(verdict, evals, amber, green):
        return {"verdict": verdict, "evaluations": evals, "first_amber": amber, "first_green": green, "cost": 1.0}
    return {"i": 0, "rng_seed": 1, "off": t(*off), "warm": t(*warm), "used": used, "model_id": "m", "reason": "",
            "reach_off_cost": reach}


def test_gate_passes_only_on_a_real_saving():
    fast = _row(("amber", 400, 100, 0), ("amber", 400, 40, 0))     # 60 % saved
    same = _row(("amber", 400, 100, 0), ("amber", 400, 100, 0))    # nothing saved
    v = gate.judge([fast, fast, same], 0.3)
    assert v["passed"] and v["median_saving"] == pytest.approx(0.6)
    assert not gate.judge([fast, same, same], 0.3)["passed"]
    # A red search "reaches" red at its first evaluation: nothing to save.
    red = _row(("red", 400, 0, 0), ("red", 400, 0, 0))
    assert gate.judge([red] * 5, 0.3)["median_saving"] == 0.0


def test_gate_fails_when_one_pair_ends_worse_or_the_model_was_not_used():
    fast = _row(("amber", 400, 100, 0), ("green", 60, 10, 30))
    worse = _row(("amber", 400, 100, 0), ("red", 400, 0, 0))
    v = gate.judge([fast] * 9 + [worse], 0.3)
    assert not v["passed"] and v["pairs_ending_worse"] == 1
    unused = _row(("amber", 400, 100, 0), ("amber", 400, 40, 0), used=False)
    v = gate.judge([fast] * 9 + [unused], 0.3)
    assert not v["passed"] and v["pairs_without_warm_start"] == 1
    assert not gate.judge([], 0.3)["passed"]


def test_register_refuses_a_head_that_did_not_pass(tmp_path, monkeypatch):
    cfg = config.load(config.TRAIN_DIR / "configs" / "predictor_guitar.json")
    monkeypatch.setattr(config, "out_dir", lambda _cfg: tmp_path)
    fit_report = {"model": {"sha256": "a" * 64, "file": "m.onnx", "size_bytes": 3}, "export_parity_max_abs": 0.0}
    (tmp_path / "fit.json").write_text(json.dumps(fit_report))
    manifest_path = config.ROOT / "plugins" / "native" / "models" / "manifest.json"
    before = manifest_path.read_bytes()
    said = []
    for verdict in ({"passed": False, "model_sha256": "a" * 64, "config_sha256": config.config_sha256(cfg)},
                    {"passed": True, "model_sha256": "b" * 64, "config_sha256": config.config_sha256(cfg)},
                    {"passed": True, "model_sha256": "a" * 64, "config_sha256": "0" * 64}):
        (tmp_path / "gate.json").write_text(json.dumps(verdict))
        assert card.register(cfg, said.append) == 3
    assert all("refused" in s for s in said)
    assert manifest_path.read_bytes() == before
