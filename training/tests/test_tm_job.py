# SPDX-License-Identifier: GPL-3.0-or-later
"""The `--job` form: the protocol `sonora-analyze tonematch-neural` speaks (trainer_runner.h).

The refusal and result-writing tests need no kernel. The end-to-end test
(quick budget) needs neural-render and the base library, like
test_tm_pipeline.py; it checks the files the analyze command reads back:
progress lines on stdout, then out/result.json and out/model.nam, or nothing
when the chain was kept.
"""
import io
import json
import os

import numpy as np
import pytest

from sonora_train.wavio import write_wav
from tonematch import job_cli, synthetic
from tonematch.progress import SCHEMA

TRUTH = {"drive": 22, "transformer": 35}
CHAIN = {"drive": 15, "transformer": 0}


def write_job(folder, mode="isolated", **extra):
    doc = {"schema": job_cli.JOB_SCHEMA, "mode": mode, "budget": "fast", "good_enough": True, "sample_rate": 48000,
           "baseline_score": 1.0, "reference": "reference.wav", "di": "di.wav", "teacher": "teacher.wav",
           "out_dir": "out", "quick": True}
    doc.update(extra)
    path = os.path.join(str(folder), "job.json")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(doc, f)
    return path


def tone(n, rate=48000):
    return (0.1 * np.sin(2 * np.pi * 220 * np.arange(n) / rate)).astype(np.float32)


@pytest.fixture
def small_job(tmp_path, monkeypatch):
    monkeypatch.setenv("NEURAL_RENDER", "/nonexistent/neural-render")  # read, never run, by these tests
    for name in ("reference", "di", "teacher"):
        write_wav(str(tmp_path / f"{name}.wav"), tone(48000 * 6), 48000)
    return tmp_path


def test_refusals_are_usage_errors(small_job, capsys):
    bad_schema = small_job / "bad.json"
    bad_schema.write_text('{"schema": "other/1"}')
    assert job_cli.main(["--job", str(bad_schema)]) == 2
    assert job_cli.main(["--job", str(small_job / "missing.json")]) == 2
    assert job_cli.main(["--job", write_job(small_job, mode="bogus")]) == 2
    assert job_cli.main(["--job", write_job(small_job, reference="../escape.wav")]) == 2
    assert "inside the job's folder" in capsys.readouterr().err
    write_wav(str(small_job / "teacher.wav"), tone(1000), 48000)
    assert job_cli.main(["--job", write_job(small_job)]) == 2
    assert "teacher must have the DI's length" in capsys.readouterr().err


def test_refuses_the_wrong_rate(small_job, capsys):
    write_wav(str(small_job / "reference.wav"), tone(44100 * 6, 44100), 44100)
    assert job_cli.main(["--job", write_job(small_job)]) == 2
    assert "44100 Hz" in capsys.readouterr().err


def test_a_capture_pair_must_have_one_length(small_job, capsys):
    write_wav(str(small_job / "pair_dry.wav"), tone(1000), 48000)
    assert job_cli.main(["--job", write_job(small_job, mode="capture", pair_dry="pair_dry.wav")]) == 2
    assert "pair_dry must have the reference's length" in capsys.readouterr().err


def test_a_kept_chain_writes_no_result(small_job):
    job = job_cli.build_job(write_job(small_job), io.StringIO())
    outcome = job_cli.pipeline.Outcome()  # kept = "chain"
    assert job_cli.write_result(job, outcome) is False
    assert not (small_job / "out" / "result.json").exists()


@pytest.fixture(scope="module")
def material(tmp_path_factory):
    render_bin = os.environ["NEURAL_RENDER"]
    root = tmp_path_factory.mktemp("tmjob")
    d = synthetic.known_truth(render_bin, str(root), TRUTH, CHAIN, notes=(5, 5, 4))
    return root, d


def test_end_to_end_job_leaves_what_the_analyze_command_reads(material, tmp_path):
    root, d = material
    for name, key in (("reference", "ref"), ("di", "di_b"), ("teacher", "teacher_b")):
        write_wav(str(tmp_path / f"{name}.wav"), d[key], 48000)
    out = io.StringIO()
    assert job_cli.main(["--job", write_job(tmp_path)], out=out) == 0
    lines = [json.loads(line) for line in out.getvalue().splitlines()]
    assert lines and all(line["schema"] == SCHEMA for line in lines)
    result = tmp_path / "out" / "result.json"
    assert not (tmp_path / "out" / "session").exists(), "the scratch session is gone"
    if not result.exists():
        assert not (tmp_path / "out" / "model.nam").exists()
        return
    doc = json.loads(result.read_text())
    assert doc["schema"] == job_cli.RESULT_SCHEMA and doc["model"] == "model.nam"
    assert doc["stop"] in ("done", "good_enough", "cancelled", "budget")
    assert doc["weights_use"] == "distributable" and doc["base_model_id"]
    assert doc["training"]["pipeline"] == "training/tonematch"
    assert (tmp_path / "out" / "model.nam").stat().st_size > 0
