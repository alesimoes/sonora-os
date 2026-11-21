# SPDX-License-Identifier: GPL-3.0-or-later
"""The plan's accuracy bars on known truth (plan section 7, ADR-0324 section 4). Opt-in: TM_ACCEPT=1.

Not part of `tools/train.sh test` by default because it runs a real budget
(minutes of CPU, through the machine lock). It asserts the bars; a run that
misses one fails and the miss is reported as UNMET PLAN BAR, never relaxed.

    TM_ACCEPT=1 TM_BUDGET_SECONDS=1200 tools/train.sh test tests/test_tm_acceptance.py -s

Truth is Sonora Tube Drive at chosen settings; the owner's DI (performance B)
and the held-out performance C are different seeds of our own plucks; the
baseline chain is the stage at wrong settings. The held-out ESR is measured
through the C++ kernel on C against the truth's answer on C, which no loss
ever saw.
"""
import json
import os

import numpy as np
import pytest

from sonora_train import parity
from sonora_train.wavio import write_wav
from tonematch import cli, synthetic
from tonematch.verify import esr_np

pytestmark = pytest.mark.skipif(not os.environ.get("TM_ACCEPT"), reason="opt-in: set TM_ACCEPT=1 (real budget)")

BUDGET_S = float(os.environ.get("TM_BUDGET_SECONDS", "1200"))
TRUTH = {"drive": 22, "transformer": 35}
CHAIN = {"drive": 15, "transformer": 0}
ESR_ISOLATED_BAR = 0.10   # plan section 7, mode S
ESR_CAPTURE_BAR = 0.02    # plan section 1.1, mode C


@pytest.fixture(scope="module")
def material(tmp_path_factory):
    render_bin = os.environ["NEURAL_RENDER"]
    root = tmp_path_factory.mktemp("accept")
    d = synthetic.known_truth(render_bin, str(root), TRUTH, CHAIN, notes=(10, 10, 6))
    paths = {}
    for name, arr in d.items():
        paths[name] = str(root / f"{name}.wav")
        write_wav(paths[name], arr, 48000)
    return render_bin, paths, d


def kernel_esr(render_bin, session, rep, x, truth):
    y = parity.kernel_output(render_bin, os.path.join(session, rep["model"]["path"]), x, 48000.0)
    gain = float(np.dot(y, truth) / np.dot(y, y))
    return esr_np(truth, y), esr_np(truth, gain * y)


def test_isolated_known_truth_beats_the_chain_and_reaches_the_esr_bar(material, tmp_path):
    render_bin, p, d = material
    session, rpt = tmp_path / "s", tmp_path / "report.json"
    code = cli.main(["--mode", "isolated", "--ref", p["ref"], "--di", p["di_b"], "--teacher", p["teacher_b"],
                     "--region", "0:20", "--session", str(session), "--report", str(rpt), "--budget", "fast",
                     "--budget-seconds", str(BUDGET_S), "--good-enough", "off", "--no-eco"])
    assert code == 0
    rep = json.loads(rpt.read_text())
    extra = json.loads((tmp_path / "report.json.trainer.json").read_text())
    chain_esr_c = esr_np(d["truth_b"], d["teacher_b"])
    print(f"\nisolated: kept {rep['kept']} tier {rep['tier']} baseline {rep['baseline_score']:.3f} "
          f"neural {rep.get('neural_score', float('nan')):.3f} stop {rep['stop']} {extra['seconds']:.0f} s; "
          f"chain ESR vs truth on B {chain_esr_c:.4f}")
    assert rep["kept"] == "neural", "UNMET PLAN BAR: the fit did not beat the chain"
    esr_c, esr_c_opt = kernel_esr(render_bin, str(session), rep, d["di_c"], d["truth_c"])
    print(f"isolated held-out C: ESR {esr_c:.4f} (gain-optimal {esr_c_opt:.4f}); history {extra['history'][::4]}")
    assert esr_c <= ESR_ISOLATED_BAR, f"UNMET PLAN BAR: held-out ESR {esr_c:.4f} > {ESR_ISOLATED_BAR}"


def test_capture_known_truth_reaches_exact(material, tmp_path):
    render_bin, p, d = material
    session, rpt = tmp_path / "s", tmp_path / "report.json"
    code = cli.main(["--mode", "capture", "--ref", p["truth_b"], "--di", p["di_b"], "--region", "0:20",
                     "--session", str(session), "--report", str(rpt), "--budget", "fast",
                     "--budget-seconds", str(BUDGET_S), "--good-enough", "off", "--no-eco"])
    assert code == 0
    rep = json.loads(rpt.read_text())
    extra = json.loads((tmp_path / "report.json.trainer.json").read_text())
    esr_row = next((r for r in rep["features"] if r["name"] == "esr"), None)
    print(f"\ncapture: kept {rep['kept']} tier {rep['tier']} ESR row {esr_row} stop {rep['stop']} {extra['seconds']:.0f} s")
    assert rep["kept"] == "neural" and esr_row is not None
    assert esr_row["residual"] <= ESR_CAPTURE_BAR, f"UNMET PLAN BAR: held-out ESR {esr_row['residual']:.4f}"
    assert rep["tier"] == "exact", f"UNMET PLAN BAR: tier {rep['tier']}: " + "; ".join(
        r["reason"] for r in rep["features"] if not r["passed"])
