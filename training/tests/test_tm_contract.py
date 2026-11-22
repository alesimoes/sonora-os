# SPDX-License-Identifier: GPL-3.0-or-later
"""The trainer's side of ADR-0323: progress lines, cancel and budget, the session asset, report and card.

The key sets below are copied from the C++ contract (plugins/analyze
tonematch_neural_json.cpp, plugins/native/tonematch card_tonematch.cpp,
model_asset.cpp); a change on either side shows here.
"""
import io
import json
import re

import pytest

from tonematch import assets, report
from tonematch.progress import Control, Progress

PROGRESS_KEYS = {"schema", "phase", "step", "total_steps", "loss", "eta_s", "scores", "beats_baseline"}
REPORT_KEYS = {"schema", "mode", "tier", "kept", "stop", "baseline_score", "neural_score", "model", "features"}
MODEL_KEYS = {"sha256", "path", "architecture", "eco_sha256", "eco_path"}
ROW_KEYS = {"name", "unit", "residual", "gate", "passed", "reason"}
BLOCK_KEYS = {"mode", "reference_sha256", "di_take_id", "region", "base_model_id", "separator_id",
              "separator_licence", "baseline_score", "scores", "tier", "eco_variant_sha256", "licence_label"}


class Clock:
    def __init__(self):
        self.t = 0.0

    def __call__(self):
        return self.t


def test_progress_lines_are_one_json_object_each_with_the_schema_keys():
    clock, buf = Clock(), io.StringIO()
    control = Control(budget_s=100.0, clock=clock)
    p = Progress(buf, control, clock)
    p.emit("baseline", 0, 1)
    clock.t = 10.0
    p.emit("fitting", 0, 100)
    clock.t = 20.0
    p.emit("fitting", 25, 100, loss=0.5, scores={"spectrum": 0.8, "h2": float("nan")}, beats_baseline=True)
    lines = buf.getvalue().splitlines()
    assert len(lines) == 3
    rows = [json.loads(line) for line in lines]
    for r in rows:
        assert set(r) <= PROGRESS_KEYS and {"schema", "phase", "step", "total_steps", "eta_s", "scores",
                                             "beats_baseline"} <= set(r)
        assert r["schema"] == "sonora.tonematch.progress/1"
    assert "loss" not in rows[0] and rows[2]["loss"] == 0.5
    assert rows[2]["scores"] == {"spectrum": 0.8}, "a non-finite score never reaches the window"
    assert rows[2]["eta_s"] == pytest.approx(30.0, abs=0.1), "10 s for 25 of 100 steps leaves 30 s"


def test_unknown_phase_is_refused():
    with pytest.raises(ValueError):
        Progress(io.StringIO()).emit("training", 0, 1)


def test_cancel_and_budget_stop_reasons():
    clock = Clock()
    c = Control(budget_s=60.0, clock=clock)
    assert c.stop_reason() is None
    clock.t = 61.0
    assert c.stop_reason() == "budget"
    c.cancelled = True
    assert c.stop_reason() == "cancelled", "the operator's cancel wins over the budget"


def test_asset_is_content_addressed_atomic_and_never_rewritten(tmp_path):
    nam = tmp_path / "m.nam"
    nam.write_bytes(b'{"version":"0.5.4"}')
    session = tmp_path / "session"
    sha, rel = assets.store_model(str(session), str(nam))
    assert re.fullmatch(r"[0-9a-f]{64}", sha) and rel == f"assets/tonematch/{sha}.nam"
    dest = session / rel
    assert dest.read_bytes() == nam.read_bytes()
    assert not list((session / "assets" / "tonematch").glob("*.part"))
    stamp = dest.stat().st_mtime_ns
    assets.store_model(str(session), str(nam))
    assert dest.stat().st_mtime_ns == stamp
    card_rel = assets.store_card(str(session), sha, {"id": sha})
    assert card_rel == f"assets/tonematch/{sha}.card.json" and json.loads((session / card_rel).read_text())["id"] == sha


class FakeJob:
    mode = "isolated"
    ref_sha256 = "a" * 64
    di_sha256 = "b" * 64
    di_take_id = "take-1"
    region = (10.0, 25.0)
    rate = 48000.0
    seed = 7
    pipeline_commit = "c" * 40
    config_sha256 = "d" * 64
    framework = "torch==2.15.0"
    separator_id = ""
    separator_licence = ""
    licence_label = "distributable"


class FakeOutcome:
    kept = "neural"
    stop = "done"
    tier = "matched"
    baseline_score = 1.4
    neural_score = 0.9
    sha = "e" * 64
    eco_sha = "f" * 64
    size = 20000
    base_id = "sonora-tube-base-crunch"
    base_sha256 = "1" * 64
    arch = "lstm-1x16"
    scores = {"spectrum": 0.6, "neural_score": 0.9}
    kept_res = {"spectrum": 0.6, "h2": None, "crest": 1.5}


def test_report_has_exactly_the_contract_keys_and_a_model_only_when_the_network_is_kept():
    rep = report.build_report(FakeJob, FakeOutcome)
    assert set(rep) <= REPORT_KEYS and {"schema", "mode", "tier", "kept", "stop", "baseline_score", "features"} <= set(rep)
    assert rep["schema"] == 1 and set(rep["model"]) == MODEL_KEYS
    assert rep["model"]["path"] == f"assets/tonematch/{'e' * 64}.nam" and rep["model"]["architecture"] == "lstm"
    assert all(set(r) == ROW_KEYS for r in rep["features"])
    assert rep["neural_score"] <= rep["baseline_score"], "the parser refuses a kept network that scores worse"

    class Chain(FakeOutcome):
        kept = "chain"
        neural_score = 2.0

    rep2 = report.build_report(FakeJob, Chain)
    assert "model" not in rep2 and "neural_score" not in rep2


def test_card_carries_the_training_and_tonematch_blocks():
    card = report.build_card(FakeJob, FakeOutcome)
    assert set(card["tonematch"]) <= BLOCK_KEYS
    assert {"mode", "reference_sha256", "di_take_id", "region", "base_model_id", "baseline_score", "scores", "tier",
            "licence_label"} <= set(card["tonematch"])
    assert card["tonematch"]["region"] == {"start_s": 10.0, "end_s": 25.0}
    assert card["tonematch"]["eco_variant_sha256"] == "f" * 64
    t = card["training"]
    assert {"pipeline", "pipeline_commit", "config_sha256", "datasets", "seed", "framework", "metric",
            "weights_licence", "use"} <= set(t)
    assert t["use"] == "distributable" and t["metric"]["name"] == "tone_score"
    flat = json.dumps(card)
    assert ".wav" not in flat, "no file name of the owner's audio goes on the card"


def test_nc_separator_makes_the_card_non_commercial():
    class Nc(FakeJob):
        mode = "mix"
        separator_id = "htdemucs"
        separator_licence = "CC-BY-NC-4.0"
        licence_label = "personal_non_commercial"

    class MixOutcome(FakeOutcome):
        tier = "approximate"

    card = report.build_card(Nc, MixOutcome)
    assert card["training"]["use"] == "personal_non_commercial"
    assert card["tonematch"]["licence_label"] == "personal_non_commercial"
    assert card["tonematch"]["separator_licence"] == "CC-BY-NC-4.0"
