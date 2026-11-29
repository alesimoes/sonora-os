# SPDX-License-Identifier: GPL-3.0-or-later
"""The synthetic dataset: render-batch jobs, run in parallel, and their rows.

One job per source clip. A clip is render-batch's seeded synthetic source
(decaying harmonic notes); the settings are drawn by its seeded sampler and
each render is measured as a reference region ("measure": "reference"), which
is what the predictor is asked with at run time. Training, validation and the
gate use different clip seeds and different settings seeds: nothing the gate
judges was seen in training.
"""
from __future__ import annotations

import json
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

from . import config

ROWS_SCHEMA = 1


def settings_seed(base: int, clip: int) -> int:
    # render-batch draws row i from (seed, i) alone: without the clip in the
    # seed every clip would get the same settings.
    return base * 100003 + clip


def job_for(cfg: dict, clip: int, count: int, base_seed: int) -> dict:
    return {"schema": 1, "class": cfg["class"], "seed": settings_seed(base_seed, clip), "count": count,
            "measure": "reference",
            "source": {"kind": "synthetic", "seconds": cfg["data"]["clip_seconds"], "seed": clip}}


def _run(analyze: str, job: dict, out: Path) -> Path:
    if out.exists():
        return out
    job_file = out.with_suffix(".job.json")
    job_file.write_text(json.dumps(job, sort_keys=True))
    r = subprocess.run([analyze, "render-batch", str(job_file), "--out", str(out)], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"render-batch failed for {job_file.name}: {r.stderr.strip()[-400:]}")
    return out


def generate(cfg: dict, split: str, workers: int) -> list[Path]:
    """Renders the split ("train" or "val"); a file already there is kept."""
    d = cfg["data"]
    clips = d["train_clips"] if split == "train" else d["val_clips"]
    count = d["pairs_per_clip"] if split == "train" else d["val_pairs_per_clip"]
    base = d["settings_seed"] if split == "train" else d["val_settings_seed"]
    folder = config.out_dir(cfg) / "rows"
    folder.mkdir(exist_ok=True)
    analyze = config.find_analyze()
    with ThreadPoolExecutor(max_workers=workers) as pool:
        jobs = [pool.submit(_run, analyze, job_for(cfg, clip, count, base), folder / f"{split}-{clip}.jsonl")
                for clip in clips]
        return [j.result() for j in jobs]


def read_rows(paths: list[Path]) -> tuple[np.ndarray, np.ndarray, dict]:
    """(features [N, F], settings [N, D], the header) of rows files that agree."""
    header = None
    xs, us = [], []
    for path in paths:
        with open(path) as f:
            h = json.loads(f.readline())
            if h.get("schema") != ROWS_SCHEMA or h.get("measure") != "reference":
                raise ValueError(f"{path}: not reference-measured rows of schema {ROWS_SCHEMA}")
            if header is None:
                header = h
            elif (h["dims"], h["features"]) != (header["dims"], header["features"]):
                raise ValueError(f"{path}: columns differ from the first file's")
            for line in f:
                row = json.loads(line)
                xs.append(row["f"])
                us.append(row["u"])
    if header is None or not xs:
        raise ValueError("no rows")
    return np.asarray(xs, dtype=np.float32), np.asarray(us, dtype=np.float32), header


def dataset_sha256(paths: list[Path]) -> str:
    import hashlib
    h = hashlib.sha256()
    for p in sorted(paths, key=lambda q: q.name):
        h.update(p.name.encode())
        h.update(bytes.fromhex(config.sha256_file(p)))
    return h.hexdigest()


def profile_rows(profile_params: list[str], dims: list[str]) -> list[int]:
    """For each profile row "plugin.param", the dims column it is trained on.

    The runtime writes output row i into every step of the chain that has
    that plugin and parameter (param_predictor_ort.cpp chain_from_prediction),
    so the two EQs share their rows. The row is trained on the LAST step that
    has it (the post-EQ, which shapes what is measured most directly); -1 for
    a row the chain does not search (it is trained on 0.5 and ignored).
    """
    cols = []
    for row in profile_params:
        hits = [i for i, d in enumerate(dims) if d.split(":", 1)[1] == row]
        cols.append(hits[-1] if hits else -1)
    return cols
