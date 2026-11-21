# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh tonematch: the trainer command of ADR-0323 section 5.

    tools/train.sh tonematch --mode isolated|mix|capture --ref REF.wav --di DI.wav
        --region S:E --session DIR --report report.json
        [--teacher TEACHER.wav] [--budget fast|best|quick] [--good-enough on|off]
        [--device cpu|cuda|auto] [--nam-version 0.5.4|0.6.0] [--seed N] [--no-eco]
        [--di-take-id ID] [--separator-id ID --separator-licence SPDX]
        [--licence-label distributable|personal_non_commercial]

Files are mono 32-bit float WAV at the library's rate (48 kHz).
  isolated/mix  REF is the guitar stem (or the separated stem), DI is the
                owner's DI (another performance), TEACHER is that DI through
                the baseline chain (ADR-0309), same length as DI. Without a
                TEACHER the nearest base model is the baseline.
  capture       REF is the wet signal and DI the dry of the SAME performance;
                the region applies to both, they are aligned by
                cross-correlation.
`--job FILE` instead of all of the above is the form the analyze command uses: see job_cli.py.
stdout is one JSON progress line per update (sonora.tonematch.progress/1) and
nothing else; the report is written to --report, the maintainer's extras to
<report>.trainer.json, the model and card into DIR/assets/tonematch/.
SIGTERM cancels: the best model is kept only if it beats the baseline.
Exit 0 on a finished run (kept network or kept chain, cancelled included), 1
on a failure with a sentence on stderr, 2 on a usage error (ADR-0046).
"""
import argparse
import hashlib
import json
import os
import platform
import subprocess
import sys
import time

import numpy as np
import torch

from sonora_train.wavio import read_wav

from . import config, library, pipeline, report
from .progress import Control

EXIT_FAIL, EXIT_USAGE = 1, 2


class UsageError(Exception):
    pass


class Job:
    """Everything a pipeline run reads; plain attributes so tests can build one directly."""

    out = None
    teacher = None
    wet = None
    separator_id = ""
    separator_licence = ""
    licence_label = "distributable"
    nam_version = "0.5.4"
    hidden = 32
    eco_epochs = 0
    good_enough = True
    seed = 20261121
    library_dir = library.LIBRARY_DIR
    pipeline_commit = ""
    config_sha256 = ""
    framework = ""


def sha256_file(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def parse_region(text):
    try:
        a, b = (float(v) for v in text.split(":"))
    except ValueError:
        raise UsageError("--region must be START:END in seconds, e.g. 12.5:30")
    if not (0.0 <= a < b):
        raise UsageError("--region: START must be below END")
    return a, b


def read_mono(path):
    try:
        x, rate = read_wav(path)
    except (OSError, ValueError) as e:
        raise UsageError(str(e))
    return torch.from_numpy(x), float(rate)


def cut(x, rate, region):
    a, b = int(region[0] * rate), min(len(x), int(region[1] * rate))
    if b - a < int(1.0 * rate):
        raise UsageError("the region leaves less than one second of audio")
    return x[a:b]


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0], formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--mode", required=True, choices=["isolated", "mix", "capture"])
    ap.add_argument("--ref", required=True)
    ap.add_argument("--di", required=True)
    ap.add_argument("--teacher")
    ap.add_argument("--region", required=True)
    ap.add_argument("--session", required=True)
    ap.add_argument("--report", required=True)
    ap.add_argument("--budget", default="fast", choices=["fast", "best", "quick"])
    ap.add_argument("--budget-seconds", type=float, help="override the budget's hard cap")
    ap.add_argument("--good-enough", default="on", choices=["on", "off"])
    ap.add_argument("--device", default="cpu", choices=["cpu", "cuda", "auto"])
    ap.add_argument("--threads", type=int)
    ap.add_argument("--nam-version", default="0.5.4")
    ap.add_argument("--seed", type=int, default=Job.seed)
    ap.add_argument("--hidden", type=int, help="capture mode: LSTM width (default 32; isolated/mix use the library's 16)")
    ap.add_argument("--no-eco", action="store_true")
    ap.add_argument("--di-take-id", default="")
    ap.add_argument("--separator-id", default="")
    ap.add_argument("--separator-licence", default="")
    ap.add_argument("--licence-label", default="distributable", choices=["distributable", "personal_non_commercial"])
    ap.add_argument("--library", default=library.LIBRARY_DIR)
    return ap


def build_job(args, out):
    if args.device == "cuda" and not torch.cuda.is_available():
        raise UsageError("--device cuda asked for, but torch.cuda.is_available() is False")
    region = parse_region(args.region)
    ref, r1 = read_mono(args.ref)
    di, r2 = read_mono(args.di)
    if r1 != r2:
        raise UsageError(f"the reference is {r1:.0f} Hz and the DI {r2:.0f} Hz: resample one first")
    if not 5.0 <= region[1] - region[0] <= 30.0:
        raise UsageError("--region must be 5 to 30 seconds (ADR-0323)")
    job = Job()
    job.mode, job.rate, job.region, job.out = args.mode, r1, region, out
    kind = "paired" if args.mode == "capture" else "unpaired"
    job.cfg, cap = config.for_budget(kind, args.budget)
    job.ref_sha256, job.di_sha256 = sha256_file(args.ref), sha256_file(args.di)
    job.di_take_id = args.di_take_id or "di-" + job.di_sha256[:12]
    if args.mode == "capture":
        job.wet, job.di = cut(ref, r1, region), cut(di, r1, region)
        job.ref = job.wet
    else:
        job.ref, job.di = cut(ref, r1, region), di
    if args.teacher and args.mode == "capture":
        print("tonematch: capture mode has an aligned truth; --teacher is ignored (the base model is the baseline)",
              file=sys.stderr)
    elif args.teacher:
        job.teacher, r3 = read_mono(args.teacher)
        if r3 != r1 or len(job.teacher) != len(job.di):
            raise UsageError("the teacher must have the DI's rate and length")
    job.session, job.good_enough, job.seed = args.session, args.good_enough == "on", args.seed
    job.nam_version = args.nam_version
    job.eco_epochs = 0 if args.no_eco else (2 if args.budget == "quick" else 20)
    job.separator_id, job.separator_licence = args.separator_id, args.separator_licence
    job.licence_label = args.licence_label
    if job.separator_licence and "NC" in job.separator_licence.upper():
        job.licence_label = "personal_non_commercial"  # the NC label propagates (ADR-0321, ADR-0323 section 4)
    job.library_dir = args.library
    job.hidden = args.hidden or 32
    job.render_bin = os.environ.get("NEURAL_RENDER", "")
    if not job.render_bin:
        raise UsageError("NEURAL_RENDER is not set: the C++ kernel verifies every export")
    job.control = Control(args.budget_seconds if args.budget_seconds is not None else cap)
    job.pipeline_commit = _git("rev-parse", "HEAD")
    job.config_sha256 = hashlib.sha256(json.dumps(job.cfg, sort_keys=True).encode()).hexdigest()
    job.framework = "torch==" + torch.__version__.split("+")[0]
    return job


def _git(*a):
    try:
        return subprocess.run(["git", *a], capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def main(argv=None, out=None):
    out = out if out is not None else sys.stdout
    argv = sys.argv[1:] if argv is None else argv
    if "--job" in argv:  # the form `sonora-analyze tonematch-neural` uses (job_cli.py)
        from . import job_cli
        return job_cli.main(argv, out)
    try:
        args = parser().parse_args(argv)
    except SystemExit as e:
        return EXIT_USAGE if e.code else 0
    try:
        job = build_job(args, out)
    except UsageError as e:
        print(f"tonematch: {e}", file=sys.stderr)
        return EXIT_USAGE
    torch.set_num_threads(args.threads or job.cfg.get("threads", 8))
    torch.manual_seed(job.seed)
    np.random.seed(job.seed)
    if args.device == "cuda" or (args.device == "auto" and torch.cuda.is_available()):
        print("tonematch: the fit runs on the CPU in this version (a 1x16 LSTM is far too small for a GPU "
              "to pay, ADR-0322)", file=sys.stderr)
    job.control.install_signals()
    t0 = time.time()
    try:
        outcome = (pipeline.run_capture if job.mode == "capture" else pipeline.run_isolated)(job)
    except (library.LibraryError, OSError, ValueError, subprocess.CalledProcessError) as e:
        print(f"tonematch: {e}", file=sys.stderr)
        return EXIT_FAIL
    rep = report.build_report(job, outcome)
    report.write_json(args.report, rep)
    extra = dict(outcome.extra, seconds=time.time() - t0, threads=torch.get_num_threads(), torch=torch.__version__,
                 python=platform.python_version(), cpu=platform.processor() or platform.machine(),
                 base_id=outcome.base_id, eco_held_out_esr=outcome.eco_esr, stop=outcome.stop, budget=args.budget,
                 config_sha256=job.config_sha256, pipeline_commit=job.pipeline_commit)
    report.write_json(args.report + ".trainer.json", extra)
    return 0


if __name__ == "__main__":
    sys.exit(main())
