# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh drumtone end to end (the module `drumtone.cli`, quick switches): progress, outputs, refusals, cancel.

Quick means 8 Shape iterations and the small net, so these runs prove the plumbing - the arguments of
drum_trainer_args(), the progress schema, the files, the exit codes - and not the quality, which
test_drum_fit.py measures on the real fit.
"""
import json
import os
import signal
import subprocess
import sys

import pytest

from drumfix import write_case
from drumtone import gen, outputs, progress

TRAIN_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def start(args, extra=()):
    return subprocess.Popen([sys.executable, "-m", "drumtone.cli", *args, "--quick", "--arch", "nano", "--threads", "2",
                             *extra], cwd=TRAIN_DIR, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)


def lines(text):
    return [json.loads(l) for l in text.splitlines() if l.strip()]


def test_a_quick_fit_writes_its_files_and_speaks_the_progress_schema(tmp_path):
    args, _ = write_case(str(tmp_path), "kick", "isolated")
    p = start(args, ["--separator", "hpss=own", "--owner-take-id", "take-1"])
    out, err = p.communicate(timeout=300)
    assert p.returncode == 0, err
    msgs = lines(out)
    assert msgs and all(m["schema"] == progress.SCHEMA for m in msgs)
    phases = [m["phase"] for m in msgs]
    assert phases[0] == "baseline" and phases[-1] == "verifying"
    assert phases.index("shape") < phases.index("timbre") < phases.index("verifying")
    assert all(m["step"] <= m["total_steps"] and m["eta_s"] >= 0 for m in msgs)
    assert "loss" not in msgs[0] and all("loss" in m for m in msgs if m["phase"] in ("shape", "timbre"))
    res = json.load(open(tmp_path / "out" / "result.json"))
    assert res["class"] == "kick" and res["mode"] == "isolated" and res["hits_used"] == 10
    assert res["kept"] in ("neural", "chain") and res["tier"] in outputs.TIER_ORDER
    assert res["voice"]["fitted"] is False and res["verified"]["shape"] in ("twin", "cpp")
    shape = json.load(open(tmp_path / "out" / "shape.json"))
    assert shape["plugin_ids"]["gate_threshold_db"] <= 0.0 and "comp_ratio" in shape["plugin_ids"]
    assert all(r["name"] and "residual" in r and "gate" in r for r in res["features"])
    for f in os.listdir(tmp_path / "out"):
        assert not f.endswith(".wav"), "no audio of the reference or the owner is written out"


def test_capture_mode_judges_the_held_out_hits_by_esr(tmp_path):
    args, _ = write_case(str(tmp_path), "snare", "capture", truth={"saturator.drive": 9.0})
    p = start(args)
    out, err = p.communicate(timeout=300)
    assert p.returncode == 0, err
    res = json.load(open(tmp_path / "out" / "result.json"))
    assert res["mode"] == "capture" and res["esr_held_out"] is not None and res["hit_split"]["held_out"] == 2


def test_too_few_clean_hits_is_exit_1_with_the_advice(tmp_path):
    args, _ = write_case(str(tmp_path), "kick", "isolated", n_owner=10)
    doc = json.load(open(tmp_path / "owner.hits.json"))
    for h in doc["hits"][3:]:
        h.update(used=False, reason="cymbal crash in the window")
    json.dump(doc, open(tmp_path / "owner.hits.json", "w"))
    p = start(args)
    out, err = p.communicate(timeout=120)
    assert p.returncode == 1 and "too few clean hits" in err and "another region" in err
    assert "Traceback" not in err and out == ""


def test_wrong_class_map_and_bad_arguments_are_refused_with_a_sentence(tmp_path):
    args, _ = write_case(str(tmp_path), "kick", "isolated")
    wrong = [a if a != "kick" else "snare" for a in args]
    p = start(wrong)
    _, err = p.communicate(timeout=60)
    assert p.returncode == 1 and "hit map is for kick" in err
    cap = list(args)
    cap[cap.index("--mode") + 1] = "capture"
    p = start(cap)
    _, err = p.communicate(timeout=60)
    assert p.returncode == 1 and "--print-audio" in err
    p = subprocess.Popen([sys.executable, "-m", "drumtone.cli", "--class", "kick"], cwd=TRAIN_DIR,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    _, err = p.communicate(timeout=60)
    assert p.returncode == 2 and "required" in err                       # usage


def test_voice_is_never_fitted_in_mix_mode(tmp_path):
    args, _ = write_case(str(tmp_path), "kick", "mix")
    p = start(args, ["--voice", "on"])
    _, err = p.communicate(timeout=60)
    assert p.returncode == 1 and "Voice is never fitted in mode mix" in err


def test_sigterm_cancels_and_leaves_a_result(tmp_path):
    args, _ = write_case(str(tmp_path), "kick", "isolated")
    p = start(args)
    first = p.stdout.readline()                       # the baseline line: the fit has started
    assert json.loads(first)["phase"] == "baseline"
    p.send_signal(signal.SIGTERM)
    out, err = p.communicate(timeout=300)
    assert p.returncode == 130, err
    res = json.load(open(tmp_path / "out" / "result.json"))
    assert res["stop"] == "cancelled"
    assert res["kept"] == "chain" or res["neural_score"] < res["baseline_score"]   # kept only if it beats the baseline
    assert not os.path.exists(tmp_path / "out" / "timbre.nam") or res["kept"] == "neural"


def test_output_blocks_follow_the_contract():
    """The card blocks of ADR-0321/0323/0325 §4 for a fit against a third-party reference."""
    class O:
        cls, mode, owner_take_id, reference_offset_s, separators = "snare", "mix", "take-9", 12.0, ["htdemucs=unclear"]
    res = {"features": [{"name": "attack.rise_ms", "residual": 0.31}], "esr_held_out": None, "reference_seconds": 20.0,
           "base_model_id": "b", "baseline_score": 0.4, "tier": "approximate", "hits_used": 8, "seed": 1,
           "neural_score": 0.3, "nam_sha256": "a" * 64, "nam_bytes": 100, "eco_sha256": "b" * 64}
    hashes = {"config": "c" * 64, "datasets": [], "reference": "d" * 64, "held_out": "e" * 64}
    blocks = outputs.card_blocks(res, O, hashes, "2.15.0+cpu")
    assert blocks["tonematch"]["licence_label"] == "personal_non_commercial"       # a record's weights never ship
    assert blocks["tonematch"]["region"] == {"start_s": 12.0, "end_s": 32.0}
    assert blocks["tonematch_drum"] == {"class": "snare", "hits_used": 8, "blend": 0.0,
                                         "separators": [{"id": "htdemucs", "licence": "unclear"}]}
    assert blocks["training"]["use"] == "personal_non_commercial" and blocks["training"]["framework"] == "torch==2.15.0"
    O.mode, O.separators = "capture", []
    own = outputs.card_blocks({**res, "tier": "exact"}, O, hashes, "2.15.0")
    assert own["tonematch"]["licence_label"] == "distributable" and own["tonematch_drum"]["separators"] == []
    for lic, nc in (("CC-BY-NC-4.0", True), ("personal_non_commercial", True), ("unclear", False), ("MIT", False)):
        assert outputs.is_non_commercial(lic) is nc, lic
    O.separators = ["larsnet=CC-BY-NC-4.0"]                       # an NC separator makes even a capture label NC
    assert outputs.card_blocks(res, O, hashes, "2.15.0")["tonematch"]["licence_label"] == "personal_non_commercial"


def test_a_kept_network_is_exported_with_its_eco_and_card(tmp_path, monkeypatch):
    """The export path in one process. The fit is stubbed to say the network won (a quick run seldom does):
    what is checked is what comes after - the .nam files, their hashes, the card blocks - not the fit."""
    from drumtone import cli, timbre_fit, wavenet
    from sonora_train.dataset import sha256_files
    from sonora_train.nam_io import read_nam as read_lstm

    real = timbre_fit.fit_timbre

    def says_it_won(*a, **k):
        info = real(*a, **{**k, "steps": 2})
        return {**info, "beats_shape": True}

    monkeypatch.setattr(timbre_fit, "fit_timbre", says_it_won)
    args, _ = write_case(str(tmp_path), "kick", "isolated")
    proposal = {"schema": 1, "steps": [
        {"plugin_id": "org.sonora.saturator", "params": [{"id": "drive", "value": 36.0}]},
        {"plugin_id": "compressor", "params": [{"id": "threshold", "value": -60.0}, {"id": "ratio", "value": 20.0}]}]}
    (tmp_path / "baseline.json").write_text(json.dumps(proposal))
    code = cli.main(args + ["--quick", "--arch", "nano", "--threads", "2", "--baseline", str(tmp_path / "baseline.json"),
                            "--separator", "hpss=own"])
    assert code == 0
    out = tmp_path / "out"
    res = json.load(open(out / "result.json"))
    assert res["kept"] == "neural" and res["has_model"] is True
    net, rate = wavenet.read_nam(str(out / "timbre.nam"))
    assert rate == 48000 and res["nam_sha256"] == sha256_files(str(out / "timbre.nam"))
    eco, _ = read_lstm(str(out / "timbre_eco.nam"))
    assert eco.hidden_size == 16 and res["eco_sha256"] == sha256_files(str(out / "timbre_eco.nam"))
    card = json.load(open(out / "timbre.card.json"))
    assert card["file"]["sha256"] == res["nam_sha256"]
    assert card["tonematch"]["tier"] == res["tier"] and card["tonematch"]["eco_variant_sha256"] == res["eco_sha256"]
    assert card["tonematch"]["licence_label"] == "personal_non_commercial"
    assert card["tonematch_drum"]["hits_used"] == 10 and card["tonematch_drum"]["blend"] == 0.0
    assert card["training"]["pipeline"] == "training/drumtone" and card["training"]["use"] == "personal_non_commercial"
    assert {d["id"] for d in card["training"]["datasets"]} == {"owner-track-region", "reference-region"}
    assert all(len(d["sha256"]) == 64 for d in card["training"]["datasets"])
