# SPDX-License-Identifier: GPL-3.0-or-later
"""The CLI end to end on known truth (quick budget; needs neural-render, like test_export).

Truth is Sonora Tube Drive at settings we choose; the reference is the truth
played from performance A, the owner's DI is performance B, the "baseline
chain" is the same stage at wrong settings. The quick budget proves the
mechanics and the invariants (never worse than the chain, session untouched
when the chain wins, exact only with a measured ESR); the accuracy bar is
test_tm_acceptance.py.
"""
import io
import json
import os
import signal
import subprocess
import sys

import numpy as np
import pytest

from sonora_train.wavio import write_wav
from tonematch import cli, library, synthetic
from tonematch.progress import SCHEMA

HERE = os.path.dirname(os.path.abspath(__file__))
TRAIN = os.path.normpath(os.path.join(HERE, ".."))
TRUTH = {"drive": 22, "transformer": 35}
CHAIN = {"drive": 15, "transformer": 0}


@pytest.fixture(scope="module")
def render_bin():
    return os.environ["NEURAL_RENDER"]


@pytest.fixture(scope="module")
def material(tmp_path_factory, render_bin):
    root = tmp_path_factory.mktemp("tm")
    d = synthetic.known_truth(render_bin, str(root), TRUTH, CHAIN, notes=(5, 5, 4))
    paths = {}
    for name, arr in d.items():
        paths[name] = str(root / f"{name}.wav")
        write_wav(paths[name], arr, 48000)
    return root, paths, d


def run_cli(args, session, report_path):
    out = io.StringIO()
    code = cli.main(["--session", str(session), "--report", str(report_path), "--budget", "quick",
                     "--region", "0:10", "--no-eco"] + args, out=out)
    return code, [json.loads(line) for line in out.getvalue().splitlines()]


def check_invariants(rep, session, lines):
    assert rep["schema"] == 1 and rep["kept"] in ("neural", "chain")
    assert all(line["schema"] == SCHEMA for line in lines)
    phases = [line["phase"] for line in lines]
    assert phases[0] == "baseline" and phases[-1] == "verifying"
    order = [["baseline", "warm_start", "fitting", "verifying"].index(ph) for ph in phases]
    assert order == sorted(order), "phases only move forward"
    assets = session / "assets" / "tonematch"
    if rep["kept"] == "neural":
        assert rep["neural_score"] < rep["baseline_score"], "never worse than the chain"
        sha = rep["model"]["sha256"]
        assert rep["model"]["path"] == f"assets/tonematch/{sha}.nam"
        import hashlib
        assert hashlib.sha256((session / rep["model"]["path"]).read_bytes()).hexdigest() == sha
        card = json.loads((assets / f"{sha}.card.json").read_text())
        assert card["tonematch"]["tier"] == rep["tier"] and card["training"]["use"] == "distributable"
    else:
        assert "model" not in rep and not assets.exists(), "a kept chain leaves the session untouched"


def test_isolated_quick_end_to_end(material, tmp_path, render_bin):
    root, p, d = material
    session, rpt = tmp_path / "s", tmp_path / "report.json"
    code, lines = run_cli(["--mode", "isolated", "--ref", p["ref"], "--di", p["di_b"], "--teacher", p["teacher_b"]],
                          session, rpt)
    assert code == 0
    rep = json.loads(rpt.read_text())
    check_invariants(rep, session, lines)
    extra = json.loads((tmp_path / "report.json.trainer.json").read_text())
    assert extra["parity_max_abs_diff"] <= 1e-5, "the exported file computes in the kernel what PyTorch computes"
    assert rep["tier"] in ("matched", "approximate", "not_reached") and rep["mode"] == "isolated"
    assert any(line["phase"] == "fitting" and line["step"] > 0 for line in lines)


def test_cancel_before_any_step_keeps_the_session_untouched(material, tmp_path, monkeypatch):
    root, p, d = material
    from tonematch import progress
    monkeypatch.setattr(progress.Control, "install_signals", lambda self: setattr(self, "cancelled", True))
    session, rpt = tmp_path / "s", tmp_path / "report.json"
    code, lines = run_cli(["--mode", "mix", "--ref", p["ref"], "--di", p["di_b"]], session, rpt)
    assert code == 0
    rep = json.loads(rpt.read_text())
    assert rep["stop"] == "cancelled" and rep["mode"] == "mix"
    check_invariants(rep, session, lines)
    assert rep["kept"] == "chain", "no steps ran: the network is the baseline and does not beat it"
    assert rep["tier"] != "matched", "a mix never claims more than approximate"


def test_sigterm_cancels_a_running_fit(material, tmp_path):
    root, p, d = material
    session, rpt = tmp_path / "s", tmp_path / "report.json"
    cmd = [sys.executable, "-m", "tonematch.cli", "--mode", "isolated", "--ref", p["ref"], "--di", p["di_b"],
           "--region", "0:10", "--session", str(session), "--report", str(rpt), "--budget", "best", "--no-eco"]
    proc = subprocess.Popen(cmd, cwd=TRAIN, stdout=subprocess.PIPE, text=True, env=dict(os.environ))
    try:
        for line in proc.stdout:  # progress-bounded: the first fitting line, however long the start takes
            if json.loads(line)["phase"] == "fitting":
                break
        proc.send_signal(signal.SIGTERM)
        rest = proc.stdout.read()
        assert proc.wait(timeout=600) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
    rep = json.loads(rpt.read_text())
    assert rep["stop"] == "cancelled"
    assert all(json.loads(line)["schema"] == SCHEMA for line in rest.splitlines())
    check_invariants(rep, session, [{"schema": SCHEMA, "phase": "baseline"}, {"schema": SCHEMA, "phase": "verifying"}])


def test_capture_quick_aligns_the_reamp_delay_and_never_claims_exact_without_esr(material, tmp_path):
    root, p, d = material
    delay = 123
    wet = np.concatenate([np.zeros(delay, np.float32), d["truth_b"]])
    wet_path = str(root / "wet_delayed.wav")
    write_wav(wet_path, wet, 48000)
    session, rpt = tmp_path / "s", tmp_path / "report.json"
    code, lines = run_cli(["--mode", "capture", "--ref", wet_path, "--di", p["di_b"]], session, rpt)
    assert code == 0
    rep = json.loads(rpt.read_text())
    extra = json.loads((tmp_path / "report.json.trainer.json").read_text())
    assert extra["align_lag_samples"] == delay
    check_invariants(rep, session, lines)
    assert extra["parity_max_abs_diff"] <= 1e-5
    if rep["tier"] == "exact":
        card = json.loads((session / "assets" / "tonematch" / f"{rep['model']['sha256']}.card.json").read_text())
        assert card["training"]["metric"]["name"] == "esr" and card["training"]["metric"]["value"] <= 0.02


def test_refusals_are_sentences_and_exit_2(material, tmp_path, capsys):
    root, p, d = material
    base = ["--session", str(tmp_path / "s"), "--report", str(tmp_path / "r.json"), "--budget", "quick"]
    assert cli.main(base + ["--mode", "isolated", "--ref", p["ref"], "--di", p["di_b"], "--region", "0:2"]) == 2
    assert "5 to 30 seconds" in capsys.readouterr().err
    assert cli.main(base + ["--mode", "isolated", "--ref", str(tmp_path / "nope.wav"), "--di", p["di_b"],
                            "--region", "0:10"]) == 2
    assert cli.main(base + ["--mode", "bogus", "--ref", p["ref"], "--di", p["di_b"], "--region", "0:10"]) == 2
    assert not (tmp_path / "s").exists()


def test_library_is_pinned_and_refuses_tampering(tmp_path):
    members = library.load_library()
    assert len(members) >= 3 and all(m["use"] == "distributable" for m in members)
    import shutil
    copy = tmp_path / "lib"
    shutil.copytree(library.LIBRARY_DIR, copy)
    first = json.loads((copy / "manifest.json").read_text())["models"][0]["file"]
    with open(copy / first, "ab") as f:
        f.write(b" ")
    with pytest.raises(library.LibraryError):
        library.load_library(str(copy))
    for m in members:
        assert os.path.getsize(m["path"]) <= 2 * 1024 * 1024
