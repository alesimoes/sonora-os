# SPDX-License-Identifier: GPL-3.0-or-later
"""`tools/train.sh tonematch --job FILE`: the trainer as `sonora-analyze tonematch-neural` runs it.

The analyze command (plugins/analyze/src/tonematch_neural/trainer_runner.h)
has already isolated the reference, cut the region, aligned a capture pair
and run the native-chain baseline; it hands this process a work folder:

    job.json     schema sonora.tonematch.job/1, paths relative to its folder
    *.wav        reference, di, teacher, [pair_dry]: mono 32-bit float, 48 kHz
    out/         where this process writes model.nam, [eco.nam], result.json

stdout is the progress lines (sonora.tonematch.progress/1) and nothing else.
SIGTERM cancels: the best network is kept only when it beats the chain, else
no result.json is written and the analyze command keeps the chain. The
analyze command re-verifies the model through the C++ kernel and applies the
never-worse rule itself; the result here is the trainer's own claim.

Exit 0 on a finished run (a kept chain included, cancelled included), 1 on a
failure (a sentence on stderr), 2 on a usage error (ADR-0046).
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys

import numpy as np
import torch

from . import assets, config, library, pipeline, report
from .cli import EXIT_FAIL, EXIT_USAGE, Job, UsageError, _git, read_mono, sha256_file
from .progress import Control

JOB_SCHEMA = "sonora.tonematch.job/1"
RESULT_SCHEMA = "sonora.tonematch.result/1"
RATE = 48000.0


def _read_job_json(path):
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
    except (OSError, ValueError) as e:
        raise UsageError(f"{path}: {e}")
    if not isinstance(doc, dict) or doc.get("schema") != JOB_SCHEMA:
        raise UsageError(f"{path}: not a {JOB_SCHEMA} job")
    if doc.get("mode") not in ("capture", "isolated", "mix"):
        raise UsageError("the job's mode must be capture, isolated or mix")
    if doc.get("budget", "fast") not in ("fast", "best"):
        raise UsageError("the job's budget must be fast or best")
    return doc


def _wav(folder, doc, key, required=True):
    name = doc.get(key)
    if not name:
        if required:
            raise UsageError(f"the job has no '{key}'")
        return None
    if os.path.isabs(name) or ".." in name.replace("\\", "/").split("/"):
        raise UsageError(f"'{key}' must stay inside the job's folder")
    x, rate = read_mono(os.path.join(folder, name))
    if rate != RATE:
        raise UsageError(f"{name} is {rate:.0f} Hz; the trainer takes {RATE:.0f}")
    return x


def build_job(job_path, out, library_dir=None, render_bin=None):
    """A cli.Job from a job file. Paths are read here and nowhere else."""
    doc = _read_job_json(job_path)
    folder = os.path.dirname(os.path.abspath(job_path))
    out_dir = os.path.join(folder, doc.get("out_dir", "out"))
    mode = doc["mode"]
    budget = "quick" if doc.get("quick") else doc.get("budget", "fast")
    ref = _wav(folder, doc, "reference")
    job = Job()
    job.mode, job.rate, job.out = mode, RATE, out
    job.region = (0.0, len(ref) / RATE)  # the analyze command owns the card's real region
    kind = "paired" if mode == "capture" else "unpaired"
    job.cfg, cap = config.for_budget(kind, budget)
    ref_path = os.path.join(folder, doc["reference"])
    di_path = os.path.join(folder, doc["di"])
    job.ref_sha256, job.di_sha256 = sha256_file(ref_path), sha256_file(di_path)
    job.di_take_id = "di-" + job.di_sha256[:12]
    if mode == "capture":
        dry = _wav(folder, doc, "pair_dry")
        if len(dry) != len(ref):
            raise UsageError("pair_dry must have the reference's length")
        job.wet, job.di, job.ref = ref, dry, ref
    else:
        job.ref, job.di = ref, _wav(folder, doc, "di")
        job.teacher = _wav(folder, doc, "teacher", required=False)
        if job.teacher is not None and len(job.teacher) != len(job.di):
            raise UsageError("the teacher must have the DI's length")
    job.out_dir = out_dir
    # The session only exists for the pipeline's own bookkeeping; the files the
    # analyze command takes are copied out of it to out/.
    job.session = os.path.join(out_dir, "session")
    job.good_enough = bool(doc.get("good_enough", True))
    job.eco_epochs = 2 if budget == "quick" else 20
    job.library_dir = library_dir or library.LIBRARY_DIR
    job.render_bin = render_bin if render_bin is not None else os.environ.get("NEURAL_RENDER", "")
    if not job.render_bin:
        raise UsageError("NEURAL_RENDER is not set: the C++ kernel verifies every export")
    job.control = Control(cap)
    job.pipeline_commit = _git("rev-parse", "HEAD")
    job.config_sha256 = hashlib.sha256(json.dumps(job.cfg, sort_keys=True).encode()).hexdigest()
    job.framework = "torch==" + torch.__version__.split("+")[0]
    return job


def _read_card(job, outcome):
    path = os.path.join(job.session, assets.card_relative_path(outcome.sha))
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def write_result(job, outcome):
    """model.nam, [eco.nam] and result.json in out/; nothing at all when the chain was kept."""
    if outcome.kept != "neural":
        return False
    os.makedirs(job.out_dir, exist_ok=True)
    shutil.copyfile(os.path.join(job.session, assets.model_relative_path(outcome.sha)),
                    os.path.join(job.out_dir, "model.nam"))
    result = {"schema": RESULT_SCHEMA, "stop": outcome.stop, "model": "model.nam", "architecture": "lstm",
              "base_model_id": outcome.base_id, "weights_use": job.licence_label,
              "training": _read_card(job, outcome)["training"]}
    if outcome.eco_sha:
        shutil.copyfile(os.path.join(job.session, assets.model_relative_path(outcome.eco_sha)),
                        os.path.join(job.out_dir, "eco.nam"))
        result["eco"] = "eco.nam"
    report.write_json(os.path.join(job.out_dir, "result.json"), result)
    return True


def main(argv=None, out=None):
    out = out if out is not None else sys.stdout
    ap = argparse.ArgumentParser(prog="train.sh tonematch")
    ap.add_argument("--job", required=True)
    ap.add_argument("--threads", type=int)
    ap.add_argument("--library", default=None)
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return EXIT_USAGE if e.code else 0
    try:
        job = build_job(args.job, out, args.library)
    except UsageError as e:
        print(f"tonematch: {e}", file=sys.stderr)
        return EXIT_USAGE
    torch.set_num_threads(args.threads or job.cfg.get("threads", 8))
    torch.manual_seed(job.seed)
    np.random.seed(job.seed)
    job.control.install_signals()
    try:
        outcome = (pipeline.run_capture if job.mode == "capture" else pipeline.run_isolated)(job)
        write_result(job, outcome)
    except (library.LibraryError, OSError, ValueError, subprocess.CalledProcessError) as e:
        print(f"tonematch: {e}", file=sys.stderr)
        return EXIT_FAIL
    finally:
        shutil.rmtree(os.path.join(job.out_dir, "session"), ignore_errors=True)
    return 0
