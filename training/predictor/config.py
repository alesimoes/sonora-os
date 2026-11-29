# SPDX-License-Identifier: GPL-3.0-or-later
"""The run's configuration: one JSON file, and the hash that names a run.

The hash covers every value that changes the data or the weights, in a
canonical form, so two runs with the same hash and the same sonora-analyze
build produce the same files.
"""
from __future__ import annotations

import hashlib
import json
import os
import subprocess
from pathlib import Path

TRAIN_DIR = Path(__file__).resolve().parent.parent
ROOT = TRAIN_DIR.parent

REQUIRED = ("name", "class", "seed", "data", "model", "train", "gate")


def load(path: str | os.PathLike) -> dict:
    path = Path(path)
    if not path.exists() and (ROOT / path).exists():
        path = ROOT / path  # tools/train.sh runs from training/; a path from the repository root is meant
    cfg = json.loads(path.read_text())
    missing = [k for k in REQUIRED if k not in cfg]
    if missing:
        raise ValueError(f"{path}: missing {', '.join(missing)}")
    if cfg["class"] != "guitar":
        raise ValueError(f"{path}: only the guitar head has a gate command (predictor-gate)")
    cfg["_path"] = str(path.resolve())
    return cfg


def config_sha256(cfg: dict) -> str:
    body = {k: v for k, v in cfg.items() if not k.startswith("_")}
    return hashlib.sha256(json.dumps(body, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def out_dir(cfg: dict) -> Path:
    d = TRAIN_DIR / "out" / "predictor" / f"{cfg['name']}-{config_sha256(cfg)[:12]}"
    d.mkdir(parents=True, exist_ok=True)
    return d


def find_analyze() -> str:
    """SONORA_ANALYZE, else the newest sonora-analyze under a build folder."""
    env = os.environ.get("SONORA_ANALYZE")
    if env:
        return env
    found = [p for pattern in ("build*/sonora-analyze", ".micro-build/**/sonora-analyze")
             for p in ROOT.glob(pattern) if p.is_file() and os.access(p, os.X_OK)]
    if not found:
        raise SystemExit("predictor: sonora-analyze not built: set SONORA_ANALYZE or build the target")
    return str(max(found, key=lambda p: p.stat().st_mtime))


def git_commit() -> str:
    try:
        return subprocess.run(["git", "-C", str(ROOT), "rev-parse", "HEAD"], check=True, capture_output=True,
                              text=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "0" * 40


def sha256_file(path: str | os.PathLike) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()
