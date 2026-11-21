# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh fit CONFIG: render, train, export, and judge a capture.

    tools/train.sh fit configs/tube_drive.json [--device auto|cpu|cuda] [--epochs N] [--no-export]

Steps (ADR-0321 §2, §7): render the dataset with neural-render, train the
LSTM, write the `.nam`, run it through the C++ kernel on the held-out test
set (the ESR printed is the product's, not PyTorch's), check export parity,
and write out/<name>/report.json with everything a card's `training` block
needs. Reproducible means the same data hashes, config and seed give a model
that passes the same gates; the shipped file is pinned by its sha256 and is
never retrained by CI.
"""
import argparse
import json
import os
import platform
import subprocess
import sys
import time

import numpy as np
import torch

from . import parity
from .dataset import load_pair, render_dataset, sha256_files
from .model import NamLstm
from .nam_io import export_nam
from .trainer import train
from .wavio import read_wav

PIPELINE = "training/sonora_train"


def git(*args):
    try:
        return subprocess.run(["git", *args], capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def pick_device(name):
    if name == "auto":
        return "cuda" if torch.cuda.is_available() else "cpu"
    if name == "cuda" and not torch.cuda.is_available():
        raise SystemExit("fit: --device cuda asked for, but torch.cuda.is_available() is False")
    return name


def kernel_esr(render_bin, nam_path, entry):
    """ESR of the exported file through the C++ kernel on a rendered (input, target) pair."""
    x, y, rate = load_pair(entry)
    out = parity.kernel_output(render_bin, nam_path, x.numpy(), rate)
    return float(np.sum((y.numpy() - out) ** 2) / np.sum(y.numpy() ** 2)), x.numpy(), out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("config")
    ap.add_argument("--device", default="auto", choices=["auto", "cpu", "cuda"])
    ap.add_argument("--epochs", type=int)
    ap.add_argument("--threads", type=int)
    ap.add_argument("--layers", type=int, help="experiment: another depth (never exports)")
    ap.add_argument("--hidden", type=int, help="experiment: another width (never exports)")
    ap.add_argument("--lr", type=float, help="experiment: another starting learning rate (never exports)")
    ap.add_argument("--epoch-fraction", type=float, help="a fraction of an epoch's steps, for a pilot run")
    ap.add_argument("--no-export", action="store_true", help="write the .nam under out/ and leave the shipped one alone")
    args = ap.parse_args(argv)

    config = os.path.abspath(args.config)
    here = os.path.dirname(config)
    with open(config, "rb") as f:
        cfg = json.loads(f.read())
    cfg_sha = sha256_files(config)
    experiment = any(v is not None for v in (args.layers, args.hidden, args.lr))
    if experiment:
        # An experiment is a variation of the config, kept under its own name and never exported.
        args.no_export = True
        cfg["model"]["num_layers"] = args.layers or cfg["model"]["num_layers"]
        cfg["model"]["hidden_size"] = args.hidden or cfg["model"]["hidden_size"]
        cfg["train"]["lr"] = args.lr or cfg["train"]["lr"]
        cfg["name"] += f"-x{cfg['model']['num_layers']}x{cfg['model']['hidden_size']}"
    tc = dict(cfg["train"])
    if args.epochs:
        tc["epochs"] = args.epochs
    if args.epoch_fraction:
        tc["epoch_fraction"] = args.epoch_fraction
    render_bin = os.environ["NEURAL_RENDER"]
    out_dir = os.path.normpath(os.path.join(here, "..", "out", cfg["name"]))
    data_dir = os.path.join(os.path.dirname(out_dir), cfg["name"].split("-x")[0], "data")
    os.makedirs(out_dir, exist_ok=True)

    torch.manual_seed(cfg["seed"])
    np.random.seed(cfg["seed"])
    torch.set_num_threads(args.threads or tc.get("threads", 8))
    torch.use_deterministic_algorithms(True, warn_only=True)
    device = pick_device(args.device)
    print(f"fit: {cfg['name']}  device {device}  torch {torch.__version__}  threads {torch.get_num_threads()}")

    t0 = time.time()
    sets, rate = render_dataset(render_bin, os.path.normpath(os.path.join(here, cfg["job"])),
                                data_dir)
    t_render = time.time() - t0
    for name, info in sets.items():
        print(f"data {name}: {info['frames']} frames ({info['frames'] / rate / 60:.1f} min), sha256 {info['sha256'][:16]}...")

    model = NamLstm(cfg["model"]["num_layers"], cfg["model"]["hidden_size"])
    n_params = sum(p.numel() for p in model.parameters())
    result = train(model, load_pair(sets["train"]), load_pair(sets["val"]), tc, device, seed=cfg["seed"])
    model.cpu()

    nam_path = os.path.join(out_dir, cfg["name"] + ".nam")
    if not args.no_export:
        nam_path = os.path.normpath(os.path.join(here, cfg["export"]["path"]))
    size = export_nam(model, nam_path, rate, cfg["export"]["name"],
                      note="Self-capture of Sonora Tube Drive (plugins/native/tube); see brain/models/ and ADR-0322.")
    print(f"export: {nam_path} ({size} bytes)")

    test_esr, x_test, y_kernel = kernel_esr(render_bin, nam_path, sets["test"])
    val_esr, _, _ = kernel_esr(render_bin, nam_path, sets["val"])
    print(f"kernel ESR: test {test_esr:.5f}  val {val_esr:.5f}  (torch best val {result['best_val_esr']:.5f})")
    diff, _, _ = parity.max_abs_diff(nam_path, x_test[:int(rate * 5)], rate, render_bin)
    print(f"parity (first 5 s of test): max abs diff {diff:.3e}  limit {parity.LIMIT:.0e}")

    report = {
        "name": cfg["name"], "device": device, "torch": torch.__version__, "python": platform.python_version(),
        "cuda": torch.version.cuda, "gpu": torch.cuda.get_device_name(0) if device == "cuda" else None,
        "cpu": platform.processor() or platform.machine(), "threads": torch.get_num_threads(),
        "params": n_params, "weights": size, "rate": rate, "seed": cfg["seed"],
        "render_seconds": t_render, "train_seconds": result["seconds"], "best_epoch": result["best_epoch"],
        "steps_per_epoch": result["steps_per_epoch"], "history": result["history"],
        "val_esr_torch": result["best_val_esr"], "val_esr_kernel": val_esr, "test_esr_kernel": test_esr,
        "parity_max_abs_diff": diff,
        "pipeline_commit": git("rev-parse", "HEAD"), "training_dirty": bool(git("status", "--porcelain", "--", "training")),
        "config_sha256": cfg_sha,
        "datasets": {n: {"sha256": i["sha256"], "frames": i["frames"]} for n, i in sets.items()},
        "nam_sha256": sha256_files(nam_path), "nam_path": nam_path,
    }
    with open(os.path.join(out_dir, "report.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, indent=1)
    print(f"report: {os.path.join(out_dir, 'report.json')}  training time {result['seconds']:.0f} s on {device}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
